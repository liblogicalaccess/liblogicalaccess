/**
 * Host side DESFire EV2 / EV3 / DUOX Transaction Management, without a card :
 * - decoding of CommitTransaction / Transaction MAC file responses,
 * - TMI tracking lifecycle (configuration, commit, abort, application change),
 * - per card configuration rules (EV2 / EV3 / DUOX).
 */

#include <limits>
#include <gtest/gtest.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/transactionresponse.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/transactionmaccrypto.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816resultchecker.hpp>

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <type_traits>

#include <cstdint>

using namespace logicalaccess;
using namespace logicalaccess::TransactionManagement;

namespace
{

constexpr unsigned char TM_FILE_NO   = 0x0F;
constexpr unsigned char DATA_FILE_NO = 0x01;

ByteVector sequence(std::size_t size, std::uint8_t first)
{
    ByteVector data(size);
    for (std::size_t i = 0; i < size; ++i)
        data[i] = static_cast<std::uint8_t>(first + i);
    return data;
}

// Reference transaction : CommitReaderID (not authenticated) then WriteData(file 1, offset 0, DE AD BE EF)
const ByteVector REFERENCE_KEY = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                                  0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};
const ByteVector REFERENCE_UID = {0x04, 0x6F, 0x48, 0x8A, 0x1C, 0x1E, 0x90};
const ByteVector REFERENCE_READER_ID = {0x28, 0xBF, 0x19, 0x82, 0xBE, 0x08, 0x6F, 0xBC,
                                        0x60, 0xA2, 0x2D, 0xAE, 0xB6, 0x66, 0x13, 0xEE};
const ByteVector REFERENCE_PAYLOAD = {0xDE, 0xAD, 0xBE, 0xEF};

/**
 * \brief Exposes the host side lifecycle hooks the card commands call, to simulate a transaction.
 */
template <typename Base>
class TransactionProbe : public Base
{
  public:
    using Base::hasCommittedTransactionMACInput;
    using Base::initializeTransactionMACInputTracking;
    using Base::onTransactionAborted;
    using Base::onTransactionCommitted;
    using Base::resetApplicationTransactionState;
    using Base::shouldTrackTransactionInput;

    /** \brief What a successful tracked WriteData appends (same path as the real writeData()). */
    void simulateWriteData(unsigned char fileNo, std::uint32_t offset, const ByteVector &data)
    {
        this->trackTransactionInput(fileNo, [fileNo, offset, &data](DESFireTransactionMACInput &update) {
            update.appendWriteData(fileNo, offset, data);
        });
    }

    /** \brief Host ReaderID state of the ongoing transaction (only maintained while tracking is active). */
    bool readerIDCommittedFlag() const noexcept
    {
        return this->readerIDCommitted_;
    }

    /** \brief What a successful CommitReaderID appends when tracking is active (same rule as commitReaderID()). */
    void simulateCommitReaderID(const ByteVector &readerID)
    {
        if (this->transactionMACState_ != TransactionMACState::Active)
            return;
        this->appendTransactionInput([&readerID](DESFireTransactionMACInput &update) {
            update.appendCommitReaderID(readerID, false);
        });
    }
};

using EV2Probe  = TransactionProbe<DESFireEV2ISO7816Commands>;
using EV3Probe  = TransactionProbe<DESFireEV3ISO7816Commands>;
using DUOXProbe = TransactionProbe<DUOXISO7816Commands>;

} // namespace

// ----------------------------------------
// Response decoding
// ----------------------------------------

TEST(TransactionResponse, DecodesCounterLittleEndian)
{
    EXPECT_EQ(0x00000004U, decodeTransactionCounter({0x04, 0x00, 0x00, 0x00}));
    EXPECT_EQ(0x12345678U, decodeTransactionCounter({0x78, 0x56, 0x34, 0x12}));
    EXPECT_EQ(0xFFFFFFFFU, decodeTransactionCounter({0xFF, 0xFF, 0xFF, 0xFF}));
}

TEST(TransactionResponse, DecodesTransactionMAC)
{
    const auto data   = sequence(TMAC_SIZE, 0x01);
    const auto result = decodeTransactionMAC(data);

    EXPECT_EQ(ByteVector(data.begin(), data.begin() + TMC_SIZE), ByteVector(result.tmc.begin(), result.tmc.end()));
    EXPECT_EQ(ByteVector(data.begin() + TMC_SIZE, data.end()), ByteVector(result.tmv.begin(), result.tmv.end()));
}

TEST(TransactionResponse, RejectsTransactionMACOfWrongSize)
{
    EXPECT_THROW(decodeTransactionMAC(ByteVector()), LibLogicalAccessException);
    EXPECT_THROW(decodeTransactionMAC(sequence(TMAC_SIZE - 1, 0)), LibLogicalAccessException);
    EXPECT_THROW(decodeTransactionMAC(sequence(TMAC_SIZE + 1, 0)), LibLogicalAccessException);
}

TEST(TransactionResponse, DecodesTransactionSignature)
{
    const auto data   = sequence(TSIG_SIZE, 0x10);
    const auto result = decodeTransactionSignature(data);

    EXPECT_EQ(ByteVector(data.begin(), data.begin() + TMC_SIZE), ByteVector(result.tmc.begin(), result.tmc.end()));
    EXPECT_EQ(ByteVector(data.begin() + TMC_SIZE, data.end()), ByteVector(result.tsv.begin(), result.tsv.end()));
    EXPECT_THROW(decodeTransactionSignature(sequence(TMAC_SIZE, 0)), LibLogicalAccessException);
}

TEST(TransactionResponse, CommitWithoutCredential)
{
    for (bool signatureAllowed : {false, true})
    {
        EXPECT_EQ(CommitTransactionResult::Type::NoCredential,
                  decodeCommitTransactionResponse(ByteVector(), false, signatureAllowed).type);
        // Data the card shouldn't have returned
        EXPECT_THROW(decodeCommitTransactionResponse(sequence(TMAC_SIZE, 0), false, signatureAllowed),
                     LibLogicalAccessException);
    }
}

TEST(TransactionResponse, CommitWithTransactionMAC)
{
    const auto data = sequence(TMAC_SIZE, 0x20);

    for (bool signatureAllowed : {false, true})
    {
        const auto result = decodeCommitTransactionResponse(data, true, signatureAllowed);
        ASSERT_EQ(CommitTransactionResult::Type::MAC, result.type);
        EXPECT_EQ(decodeTransactionMAC(data).tmv, result.mac.tmv);
        EXPECT_EQ(decodeTransactionMAC(data).tmc, result.mac.tmc);
    }
}

TEST(TransactionResponse, CommitWithTransactionSignatureOnlyWhenAllowed)
{
    const auto data = sequence(TSIG_SIZE, 0x30);

    // DUOX
    const auto result = decodeCommitTransactionResponse(data, true, true);
    ASSERT_EQ(CommitTransactionResult::Type::Signature, result.type);
    EXPECT_EQ(decodeTransactionSignature(data).tsv, result.signature.tsv);
    EXPECT_EQ(decodeTransactionSignature(data).tmc, result.signature.tmc);

    // DESFire EV2 / EV3 have no Transaction Signature
    EXPECT_THROW(decodeCommitTransactionResponse(data, true, false), LibLogicalAccessException);
}

TEST(TransactionResponse, CommitRejectsUnexpectedSizes)
{
    for (std::size_t size : {std::size_t(0), TMC_SIZE, TMAC_SIZE - 1, TMAC_SIZE + 1, TSIG_SIZE - 1, TSIG_SIZE + 1})
    {
        EXPECT_THROW(decodeCommitTransactionResponse(sequence(size, 0), true, true), LibLogicalAccessException)
            << size;
        EXPECT_THROW(decodeCommitTransactionResponse(sequence(size, 0), true, false), LibLogicalAccessException)
            << size;
    }
}

// ----------------------------------------
// TMI tracking lifecycle
// ----------------------------------------

TEST(TransactionTracking, DisabledUntilConfigured)
{
    EV2Probe probe;

    EXPECT_FALSE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_TRUE(probe.getTransactionMACInput().empty());
}

TEST(TransactionTracking, TransactionMACTracksEveryFileButTheTransactionMACFile)
{
    EV2Probe probe;
    probe.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);

    EXPECT_TRUE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
    EXPECT_FALSE(probe.shouldTrackTransactionInput(TM_FILE_NO));

    probe.simulateWriteData(TM_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_TRUE(probe.getTransactionMACInput().empty());

    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_EQ(32U, probe.getTransactionMACInput().size()); // header block + data block
}

TEST(TransactionTracking, TransactionSignatureAloneTracksTheTMI)
{
    // Regression : TSV tracking used to require a prior configureTransactionMAC() on the same object
    DUOXProbe probe;
    probe.configureTransactionSignature(TM_FILE_NO);

    EXPECT_TRUE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
    EXPECT_FALSE(probe.shouldTrackTransactionInput(TM_FILE_NO));

    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_FALSE(probe.getTransactionMACInput().empty());

    probe.onTransactionCommitted();
    EXPECT_TRUE(probe.hasCommittedTransactionMACInput());
}

TEST(TransactionTracking, TransactionSignatureDoesNotEnableTransactionMAC)
{
    DUOXProbe probe;
    probe.configureTransactionSignature(TM_FILE_NO);
    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    probe.onTransactionCommitted();

    EXPECT_THROW((void)probe.verifyTransactionMAC(TransactionMACFileData{}), LibLogicalAccessException);
    EXPECT_THROW(probe.resetTransactionMACInput(), LibLogicalAccessException);
}

TEST(TransactionTracking, CommitKeepsTheTMIForVerificationAndStartsAnEmptyOne)
{
    EV2Probe probe;
    probe.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    const auto tmi = probe.getTransactionMACInput();

    probe.onTransactionCommitted();

    EXPECT_TRUE(probe.hasCommittedTransactionMACInput());
    EXPECT_TRUE(probe.getTransactionMACInput().empty());
    // Tracking stays active for the next transaction
    EXPECT_TRUE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_EQ(tmi, probe.getTransactionMACInput());
}

TEST(TransactionTracking, EmptyCommittedTMIIsNotVerifiable)
{
    EV2Probe probe;
    probe.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    probe.onTransactionCommitted();

    EXPECT_FALSE(probe.hasCommittedTransactionMACInput());
    EXPECT_THROW((void)probe.verifyTransactionMAC(TransactionMACFileData{}), LibLogicalAccessException);
}

TEST(TransactionTracking, AbortDiscardsThePendingTMIButKeepsTracking)
{
    EV2Probe probe;
    probe.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    probe.onTransactionCommitted();
    probe.simulateWriteData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD);

    probe.onTransactionAborted();

    EXPECT_TRUE(probe.getTransactionMACInput().empty());
    EXPECT_TRUE(probe.hasCommittedTransactionMACInput()); // the last committed TMI is untouched
    EXPECT_TRUE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
}

TEST(TransactionTracking, ApplicationResetDisablesEverything)
{
    EV2Probe probe;
    probe.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    probe.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    probe.onTransactionCommitted();

    probe.resetApplicationTransactionState();

    EXPECT_FALSE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
    EXPECT_FALSE(probe.hasCommittedTransactionMACInput());
    EXPECT_THROW(probe.resetTransactionMACInput(), LibLogicalAccessException);
}

TEST(TransactionTracking, CommitReaderIDStartsTheTMI)
{
    EV2Probe probe;
    probe.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    probe.simulateCommitReaderID(REFERENCE_READER_ID);

    ASSERT_EQ(32U, probe.getTransactionMACInput().size());
    EXPECT_EQ(DFEV2_INS_COMMIT_READERID, probe.getTransactionMACInput()[0]);
}

// ----------------------------------------
// Configuration validation, per card
// ----------------------------------------

TEST(TransactionConfiguration, EV2RequiresAES128AndSevenByteUID)
{
    EV2Probe probe;
    EXPECT_NO_THROW(probe.configureTransactionMAC(sequence(16, 0), sequence(7, 0), TM_FILE_NO));
    EXPECT_THROW(probe.configureTransactionMAC(sequence(32, 0), sequence(7, 0), TM_FILE_NO), LibLogicalAccessException);
    EXPECT_THROW(probe.configureTransactionMAC(sequence(16, 0), sequence(4, 0), TM_FILE_NO), LibLogicalAccessException);
    EXPECT_THROW(probe.configureTransactionMAC(sequence(16, 0), sequence(10, 0), TM_FILE_NO), LibLogicalAccessException);
}

TEST(TransactionConfiguration, EV3RequiresAES128AndFourSevenOrTenByteUID)
{
    EV3Probe probe;
    for (std::size_t uidSize : {4U, 7U, 10U})
        EXPECT_NO_THROW(probe.configureTransactionMAC(sequence(16, 0), sequence(uidSize, 0), TM_FILE_NO)) << uidSize;
    EXPECT_THROW(probe.configureTransactionMAC(sequence(32, 0), sequence(7, 0), TM_FILE_NO), LibLogicalAccessException);
    EXPECT_THROW(probe.configureTransactionMAC(sequence(16, 0), sequence(8, 0), TM_FILE_NO), LibLogicalAccessException);
}

TEST(TransactionConfiguration, DUOXAcceptsAES128OrAES256AndSevenOrTenByteUID)
{
    DUOXProbe probe;
    for (std::size_t keySize : {16U, 32U})
        for (std::size_t uidSize : {7U, 10U})
            EXPECT_NO_THROW(probe.configureTransactionMAC(sequence(keySize, 0), sequence(uidSize, 0), TM_FILE_NO))
                << keySize << "/" << uidSize;
    EXPECT_THROW(probe.configureTransactionMAC(sequence(24, 0), sequence(7, 0), TM_FILE_NO), LibLogicalAccessException);
    EXPECT_THROW(probe.configureTransactionMAC(sequence(16, 0), sequence(4, 0), TM_FILE_NO), LibLogicalAccessException);
}

TEST(TransactionConfiguration, FailedConfigurationDoesNotEnableTracking)
{
    EV2Probe probe;
    EXPECT_THROW(probe.configureTransactionMAC(sequence(15, 0), REFERENCE_UID, TM_FILE_NO), LibLogicalAccessException);
    EXPECT_FALSE(probe.shouldTrackTransactionInput(DATA_FILE_NO));
}

TEST(TransactionConfiguration, DUOXRejectsRestoreTransfer)
{
    DUOXProbe probe;
    EXPECT_THROW(probe.restoreTransfer(1, 2), LibLogicalAccessException);
}

// ----------------------------------------
// End to end host verification against a real card capture
// ----------------------------------------

TEST(TransactionVerification, CommandsBuildTheSameTMIAsTheBuilder)
{
    // The TMI layout itself is covered by test_transactionmacinput.cpp : the commands must route
    // each tracked operation to it unchanged, whatever the mechanism (Transaction MAC or Signature).
    DESFireTransactionMACInput expected;
    expected.appendCommitReaderID(REFERENCE_READER_ID, false);
    expected.appendWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);

    EV2Probe ev2;
    ev2.configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    ev2.simulateCommitReaderID(REFERENCE_READER_ID);
    ev2.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_EQ(expected.data(), ev2.getTransactionMACInput());

    DUOXProbe duox;
    duox.configureTransactionSignature(TM_FILE_NO);
    duox.simulateCommitReaderID(REFERENCE_READER_ID);
    duox.simulateWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    EXPECT_EQ(expected.data(), duox.getTransactionMACInput());
}

// ----------------------------------------
// Real command paths, against a scripted card
// ----------------------------------------

namespace
{

/**
 * \brief Reader side of the card double : parses every APDU sent, records it and answers from a per-instruction
 *        script (default : success without data).
 */
class ScriptedAdapter : public ISO7816ReaderCardAdapter
{
  public:
    struct Frame
    {
        unsigned char ins;
        ByteVector data;
    };

    ByteVector sendCommand(const ByteVector &apdu, long) override
    {
        if (apdu.size() < 4)
            throw std::runtime_error("Scripted card : malformed APDU.");

        Frame frame{apdu[1], ByteVector()};
        if (apdu.size() > 5)
            frame.data.assign(apdu.begin() + 5, apdu.begin() + 5 + apdu[4]);
        frames.push_back(frame);

        // Sent, but no answer came back : the outcome is unknown
        if (transportFailures.count(frame.ins) != 0)
            throw std::runtime_error("Scripted card : transport failure.");

        ByteVector answer;
        auto &queue = script[frame.ins];
        if (queue.empty())
            answer = {0x91, 0x00};
        else
        {
            answer = queue.front();
            queue.pop_front();
        }

        // As ReaderCardAdapter::sendCommand does with a real data transport
        if (getResultChecker())
            getResultChecker()->CheckResult(answer.data(), answer.size());
        return answer;
    }

    std::vector<Frame> frames;
    std::map<unsigned char, std::deque<ByteVector>> script;
    std::set<unsigned char> transportFailures;
};

/**
 * \brief Unauthenticated card double built on the real command classes : only the reader is simulated.
 */
template <typename Base>
class ScriptedCard : public TransactionProbe<Base>
{
  public:
    template <typename Chip>
    static std::unique_ptr<ScriptedCard> create()
    {
        auto card = std::make_unique<ScriptedCard>();
        // Commands only keep a weak reference to their chip : the card owns it
        card->chip_ = std::make_shared<Chip>();
        card->setChip(card->chip_);
        // No secure messaging : commands are sent as they are
        card->chip_->getCrypto()->d_auth_method = CM_LEGACY;
        card->adapter_ = std::make_shared<ScriptedAdapter>();
        // Same status word handling as a real PC/SC reader for this card
        if (std::is_same<Chip, DUOXChip>::value)
            card->adapter_->setResultChecker(std::make_shared<DUOXISO7816ResultChecker>());
        else
            card->adapter_->setResultChecker(std::make_shared<DESFireISO7816ResultChecker>());
        card->setReaderCardAdapter(card->adapter_);
        return card;
    }

    void answer(unsigned char ins, const ByteVector &data, unsigned char sw2 = 0x00)
    {
        ByteVector raw = data;
        raw.push_back(0x91);
        raw.push_back(sw2);
        adapter_->script[ins].push_back(raw);
    }

    std::size_t count(unsigned char ins) const
    {
        const auto &frames = adapter_->frames;
        return static_cast<std::size_t>(std::count_if(frames.begin(), frames.end(),
                                                      [ins](const ScriptedAdapter::Frame &frame) { return frame.ins == ins; }));
    }

    const ScriptedAdapter::Frame &lastFrame() const
    {
        return adapter_->frames.back();
    }

    void failTransport(unsigned char ins)
    {
        adapter_->transportFailures.insert(ins);
    }

    std::size_t frameCount() const
    {
        return adapter_->frames.size();
    }

    const std::vector<ScriptedAdapter::Frame> &frames() const
    {
        return adapter_->frames;
    }

  private:
    std::shared_ptr<DESFireChip> chip_;
    std::shared_ptr<ScriptedAdapter> adapter_;
};

using EV2Card  = ScriptedCard<DESFireEV2ISO7816Commands>;
using DUOXCard = ScriptedCard<DUOXISO7816Commands>;

constexpr unsigned char RECORD_FILE_NO = 0x04;
constexpr unsigned char VALUE_FILE_NO  = 0x03;
constexpr unsigned char SW2_PERMISSION_DENIED = 0x9D;

// GetFileSettings : cyclic record file, plain, free access, 16 byte records, 4 max, 1 current
const ByteVector RECORD_FILE_SETTINGS = {0x04, 0x00, 0xEE, 0xEE, 0x10, 0x00, 0x00, 0x04, 0x00, 0x00, 0x01, 0x00, 0x00};
// GetFileSettings : standard data file, plain, free access, 32 bytes
const ByteVector DATA_FILE_SETTINGS = {0x00, 0x00, 0xEE, 0xEE, 0x20, 0x00, 0x00};

std::unique_ptr<EV2Card> trackingEV2Card()
{
    auto card = EV2Card::create<DESFireEV2Chip>();
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    return card;
}

/** \brief TMV the card returns for a TMI (same derivation and truncation as the card, independent of verifyTMV()). */
TransactionMACValue cardTMV(const TransactionCounter &tmc, const ByteVector &tmi)
{
    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(REFERENCE_KEY, tmc, REFERENCE_UID);
    const ByteVector macKey(keys.macKey.begin(), keys.macKey.end());
    const ByteVector fullMAC = openssl::CMACCrypto::cmac(macKey, "aes", tmi, ByteVector(16, 0x00));

    TransactionMACValue tmv{};
    for (std::size_t i = 0; i < tmv.size(); ++i)
        tmv[i] = fullMAC[2U * i + 1U];
    return tmv;
}

ByteVector commitAnswer(const TransactionCounter &tmc, const TransactionMACValue &tmv)
{
    ByteVector answer(tmc.begin(), tmc.end());
    answer.insert(answer.end(), tmv.begin(), tmv.end());
    return answer;
}

} // namespace

TEST(TransactionCommands, WriteDataIsTrackedAfterTheCardAccepted)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    DESFireTransactionMACInput expected;
    expected.appendWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);

    EXPECT_EQ(1U, card->count(DF_INS_WRITE_DATA));
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionCommands, RejectedCommandDoesNotChangeTheTMI)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_WRITE_DATA, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW(card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionCommands, ReadDataIsTrackedWithTheReturnedData)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_READ_DATA, REFERENCE_PAYLOAD);

    EXPECT_EQ(REFERENCE_PAYLOAD, card->readData(DATA_FILE_NO, 2, 4, CM_PLAIN));

    DESFireTransactionMACInput expected;
    expected.appendReadData(DATA_FILE_NO, 2, 4, REFERENCE_PAYLOAD);
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionCommands, TransactionMACFileOperationsAreNotTracked)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_READ_DATA, sequence(TMAC_SIZE, 0));

    (void)card->readData(TM_FILE_NO, 0, TMAC_SIZE, CM_PLAIN);
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionCommands, ValueOperationsAreTracked)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_GET_VALUE, {0x64, 0x00, 0x00, 0x00});

    EXPECT_EQ(100, card->getValue(VALUE_FILE_NO, CM_PLAIN));
    card->credit(VALUE_FILE_NO, 25, CM_PLAIN);
    card->debit(VALUE_FILE_NO, 10, CM_PLAIN);
    card->limitedCredit(VALUE_FILE_NO, 5, CM_PLAIN);

    DESFireTransactionMACInput expected;
    expected.appendValueOperation(DF_INS_GET_VALUE, VALUE_FILE_NO, 100);
    expected.appendValueOperation(DF_INS_CREDIT, VALUE_FILE_NO, 25);
    expected.appendValueOperation(DF_INS_DEBIT, VALUE_FILE_NO, 10);
    expected.appendValueOperation(DF_INS_LIMITED_CREDIT, VALUE_FILE_NO, 5);
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionCommands, RecordOperationsAreTrackedWithTheRecordSize)
{
    auto card = trackingEV2Card();
    const auto record = sequence(16, 0x40);

    card->answer(DF_INS_GET_FILE_SETTINGS, RECORD_FILE_SETTINGS);
    card->writeRecord(RECORD_FILE_NO, 0, record, CM_PLAIN);

    card->answer(DF_INS_GET_FILE_SETTINGS, RECORD_FILE_SETTINGS);
    card->answer(DF_INS_READ_RECORDS, record);
    EXPECT_EQ(record, card->readRecords(RECORD_FILE_NO, 0, 1, CM_PLAIN));

    card->clearRecordFile(RECORD_FILE_NO);

    DESFireTransactionMACInput expected;
    expected.appendWriteRecord(RECORD_FILE_NO, 0, 16, record);
    expected.appendReadRecords(RECORD_FILE_NO, 0, 1, 1, 16, record);
    expected.appendClearRecordFile(RECORD_FILE_NO);
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionCommands, PartialRecordIsRejectedBeforeAnythingIsSent)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_GET_FILE_SETTINGS, RECORD_FILE_SETTINGS);

    EXPECT_THROW(card->writeRecord(RECORD_FILE_NO, 0, sequence(15, 0), CM_PLAIN), LibLogicalAccessException);
    EXPECT_EQ(0U, card->count(DF_INS_WRITE_RECORD));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionCommands, RecordOperationsRequireARecordFile)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_GET_FILE_SETTINGS, DATA_FILE_SETTINGS);
    EXPECT_THROW(card->writeRecord(DATA_FILE_NO, 0, sequence(16, 0), CM_PLAIN), LibLogicalAccessException);

    card->answer(DF_INS_GET_FILE_SETTINGS, DATA_FILE_SETTINGS);
    EXPECT_THROW((void)card->readRecords(DATA_FILE_NO, 0, 1, CM_PLAIN), LibLogicalAccessException);

    EXPECT_EQ(0U, card->count(DF_INS_WRITE_RECORD));
    EXPECT_EQ(0U, card->count(DF_INS_READ_RECORDS));
}

TEST(TransactionCommands, CommitReturnsAVerifiableTransactionMAC)
{
    auto card = trackingEV2Card();
    (void)card->commitReaderID(REFERENCE_READER_ID);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    const TransactionCounter tmc = {0x05, 0x00, 0x00, 0x00};
    const auto tmv = cardTMV(tmc, card->getTransactionMACInput());
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, tmv));

    const auto result = card->commitTransaction(true);

    EXPECT_EQ(ByteVector{0x01}, card->lastFrame().data); // Return TMC and TMV option
    ASSERT_EQ(CommitTransactionResult::Type::MAC, result.type);
    EXPECT_EQ(5U, card->decodeTransactionMACCounter(result));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_TRUE(card->verifyTransactionMAC(result.mac));

    auto tampered = result.mac;
    tampered.tmv[7] ^= 0x80;
    EXPECT_FALSE(card->verifyTransactionMAC(tampered));

    auto wrongCounter = result.mac;
    wrongCounter.tmc[0] = 0x06;
    EXPECT_FALSE(card->verifyTransactionMAC(wrongCounter));
}

TEST(TransactionCommands, CommitWithoutCredential)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    const auto result = card->commitTransaction(false);

    EXPECT_EQ(ByteVector{0x00}, card->lastFrame().data);
    EXPECT_EQ(CommitTransactionResult::Type::NoCredential, result.type);
    EXPECT_TRUE(card->hasCommittedTransactionMACInput());
    EXPECT_THROW((void)card->decodeTransactionMACCounter(result), LibLogicalAccessException);
}

TEST(TransactionCommands, EV2RejectsATransactionSignatureAnswer)
{
    auto card = trackingEV2Card();
    card->answer(DF_COMMIT_TRANSACTION, sequence(TSIG_SIZE, 0));
    EXPECT_THROW((void)card->commitTransaction(true), LibLogicalAccessException);
}

TEST(TransactionCommands, DUOXCommitReturnsATransactionSignature)
{
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionSignature(TM_FILE_NO);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    const auto answer = sequence(TSIG_SIZE, 0x01);
    card->answer(DF_COMMIT_TRANSACTION, answer);

    const auto result = card->commitTransaction(true);

    ASSERT_EQ(CommitTransactionResult::Type::Signature, result.type);
    EXPECT_EQ(decodeTransactionCounter(result.signature.tmc), card->decodeTransactionResultCounter(result));
    EXPECT_TRUE(card->hasCommittedTransactionMACInput());
}

TEST(TransactionCommands, DUOXCommitStillAcceptsATransactionMAC)
{
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    const TransactionCounter tmc = {0x01, 0x02, 0x00, 0x00};
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, card->getTransactionMACInput())));

    const auto result = card->commitTransaction(true);

    ASSERT_EQ(CommitTransactionResult::Type::MAC, result.type);
    EXPECT_EQ(0x0201U, card->decodeTransactionResultCounter(result));
    EXPECT_TRUE(card->verifyTransactionMAC(result.mac));
}

TEST(TransactionCommands, CommitReaderIDOncePerTransaction)
{
    auto card = trackingEV2Card();

    EXPECT_THROW((void)card->commitReaderID(sequence(15, 0)), LibLogicalAccessException);
    EXPECT_EQ(0U, card->count(DFEV2_INS_COMMIT_READERID));

    (void)card->commitReaderID(REFERENCE_READER_ID);
    EXPECT_THROW((void)card->commitReaderID(REFERENCE_READER_ID), LibLogicalAccessException);
    EXPECT_EQ(1U, card->count(DFEV2_INS_COMMIT_READERID));

    (void)card->commitTransaction(false);
    EXPECT_NO_THROW((void)card->commitReaderID(REFERENCE_READER_ID));
}

TEST(TransactionCommands, CommitReaderIDTracksThePreviousEncryptedReaderID)
{
    auto card = trackingEV2Card();
    const auto encryptedPrevious = sequence(16, 0xA0);
    card->answer(DFEV2_INS_COMMIT_READERID, encryptedPrevious);

    EXPECT_EQ(encryptedPrevious, card->commitReaderID(REFERENCE_READER_ID));
    EXPECT_EQ(REFERENCE_READER_ID, card->lastFrame().data);

    DESFireTransactionMACInput expected;
    expected.appendCommitReaderID(REFERENCE_READER_ID, true, encryptedPrevious);
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionCommands, CommitReaderIDRejectsAnInvalidAnswer)
{
    auto card = trackingEV2Card();
    card->answer(DFEV2_INS_COMMIT_READERID, sequence(5, 0));

    EXPECT_THROW((void)card->commitReaderID(REFERENCE_READER_ID), LibLogicalAccessException);
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionCommands, AbortDiscardsTheTransaction)
{
    auto card = trackingEV2Card();
    (void)card->commitReaderID(REFERENCE_READER_ID);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    card->abortTransaction();

    EXPECT_EQ(1U, card->count(DF_INS_ABORT_TRANSACTION));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
    EXPECT_NO_THROW((void)card->commitReaderID(REFERENCE_READER_ID)); // a new transaction can start
}

TEST(TransactionCommands, DUOXAbortDiscardsTheTransaction)
{
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionSignature(TM_FILE_NO);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    card->abortTransaction();

    EXPECT_EQ(1U, card->count(DF_INS_ABORT_TRANSACTION));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionCommands, EV2SelectApplicationResetsTheTransactionState)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    card->selectApplication(0x123456);

    EXPECT_FALSE(card->shouldTrackTransactionInput(DATA_FILE_NO));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_THROW((void)card->verifyTransactionMAC(TransactionMACFileData{}), LibLogicalAccessException);
}

// ----------------------------------------
// Transaction MAC / Transaction Signature isolation
// ----------------------------------------

TEST(TransactionMechanisms, TransactionSignatureDropsAPreviousTransactionMACKey)
{
    // e.g. DUOX : a TMAC application, then a TSV application on the same commands object
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->configureTransactionSignature(TM_FILE_NO);

    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_COMMIT_TRANSACTION, sequence(TSIG_SIZE, 0x01));
    (void)card->commitTransaction(true);

    EXPECT_TRUE(card->hasCommittedTransactionMACInput());
    EXPECT_THROW((void)card->verifyTransactionMAC(TransactionMACFileData{}), LibLogicalAccessException);
    EXPECT_THROW(card->resetTransactionMACInput(), LibLogicalAccessException);
}

TEST(TransactionMechanisms, TransactionMACCanBeReconfigured)
{
    auto card = trackingEV2Card();
    const auto otherKey = sequence(16, 0x77);
    card->configureTransactionMAC(otherKey, REFERENCE_UID, TM_FILE_NO);

    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    const TransactionCounter tmc = {0x09, 0x00, 0x00, 0x00};
    // TMV computed with the first key : must be rejected now
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, card->getTransactionMACInput())));

    EXPECT_FALSE(card->verifyTransactionMAC(card->commitTransaction(true).mac));
}


TEST(TransactionCommands, CommitReaderIDIsAppendedWhereverItIsExecuted)
{
    // CommitReaderID is not required to be first : its update is appended in execution order
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->commitReaderID(REFERENCE_READER_ID);
    card->writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN);

    DESFireTransactionMACInput expected;
    expected.appendWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    expected.appendCommitReaderID(REFERENCE_READER_ID, false);
    expected.appendWriteData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD);
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionCommands, CommitReaderIDIsNotTrackedWithoutConfiguration)
{
    auto card = EV2Card::create<DESFireEV2Chip>();
    (void)card->commitReaderID(REFERENCE_READER_ID);

    EXPECT_EQ(1U, card->count(DFEV2_INS_COMMIT_READERID));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionMechanisms, ReconfigurationForgetsThePreviousCommittedTMI)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->commitTransaction(false);
    ASSERT_TRUE(card->hasCommittedTransactionMACInput());

    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());


    auto duox = DUOXCard::create<DUOXChip>();
    duox->configureTransactionSignature(TM_FILE_NO);
    duox->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)duox->commitTransaction(false);
    ASSERT_TRUE(duox->hasCommittedTransactionMACInput());

    duox->configureTransactionSignature(TM_FILE_NO);
    EXPECT_FALSE(duox->hasCommittedTransactionMACInput());
}

// ----------------------------------------
// Failed commands : the card aborts its transaction, the host TMI follows
// ----------------------------------------

namespace
{

using EV3Card = ScriptedCard<DESFireEV3ISO7816Commands>;

constexpr unsigned char SW2_NO_CHANGES         = 0x0C;
constexpr unsigned char SW2_AID_NOT_FOUND      = 0xA0;
constexpr unsigned char SW2_COMMAND_INCOMPLETE = 0xCA;
constexpr unsigned char ISO_INS_SELECT_FILE    = 0xA4;
constexpr unsigned int TEST_AID                = 0x123456;

ByteVector trackedWrite(unsigned char fileNo, std::uint32_t offset)
{
    DESFireTransactionMACInput expected;
    expected.appendWriteData(fileNo, offset, REFERENCE_PAYLOAD);
    return expected.data();
}

std::unique_ptr<DUOXCard> trackingDUOXCard()
{
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionSignature(TM_FILE_NO);
    return card;
}

} // namespace

TEST(TransactionFailures, RejectedCommandDiscardsTheWholeTransactionInput)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_WRITE_DATA, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW(card->writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN));

    // The earlier, successful write belonged to the transaction the card just aborted
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    // Tracking goes on for the transaction the card started
    EXPECT_TRUE(card->isTransactionInputTrackingActive());
    card->writeData(DATA_FILE_NO, 8, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_EQ(trackedWrite(DATA_FILE_NO, 8), card->getTransactionMACInput());
}

TEST(TransactionFailures, RejectedUntrackedCommandDiscardsTheTransactionInput)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_GET_FILE_SETTINGS, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW((void)card->getFileSettings(DATA_FILE_NO));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionFailures, RejectedReadDiscardsTheTransactionInput)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_READ_DATA, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW((void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionFailures, RejectedValueAndRecordOperationsDiscardTheTransactionInput)
{
    const auto expectDiscarded = [](unsigned char ins, const auto &operation) {
        auto card = trackingEV2Card();
        card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
        card->answer(DF_INS_GET_FILE_SETTINGS, RECORD_FILE_SETTINGS);
        card->answer(ins, ByteVector(), SW2_PERMISSION_DENIED);

        EXPECT_ANY_THROW(operation(*card)) << "INS " << static_cast<int>(ins);
        EXPECT_TRUE(card->getTransactionMACInput().empty()) << "INS " << static_cast<int>(ins);
    };

    expectDiscarded(DF_INS_GET_VALUE, [](EV2Card &c) { (void)c.getValue(VALUE_FILE_NO, CM_PLAIN); });
    expectDiscarded(DF_INS_CREDIT, [](EV2Card &c) { c.credit(VALUE_FILE_NO, 1, CM_PLAIN); });
    expectDiscarded(DF_INS_DEBIT, [](EV2Card &c) { c.debit(VALUE_FILE_NO, 1, CM_PLAIN); });
    expectDiscarded(DF_INS_LIMITED_CREDIT, [](EV2Card &c) { c.limitedCredit(VALUE_FILE_NO, 1, CM_PLAIN); });
    expectDiscarded(DF_INS_WRITE_RECORD, [](EV2Card &c) { c.writeRecord(RECORD_FILE_NO, 0, sequence(16, 0), CM_PLAIN); });
    expectDiscarded(DF_INS_READ_RECORDS, [](EV2Card &c) { (void)c.readRecords(RECORD_FILE_NO, 0, 1, CM_PLAIN); });
    expectDiscarded(DF_INS_CLEAR_RECORD_FILE, [](EV2Card &c) { c.clearRecordFile(RECORD_FILE_NO); });
}

TEST(TransactionFailures, TransportFailureDiscardsTheTransactionInput)
{
    // Unknown outcome : discarding can only make a later verification fail, never accept an unobserved transaction
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->failTransport(DF_INS_WRITE_DATA);

    EXPECT_THROW(card->writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN), std::runtime_error);
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionFailures, FailureKeepsTheLastCommittedTransactionInput)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->commitTransaction(false);

    card->answer(DF_INS_READ_DATA, ByteVector(), SW2_PERMISSION_DENIED);
    EXPECT_ANY_THROW((void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN));

    // The committed transaction is final on the card : it stays verifiable
    EXPECT_TRUE(card->hasCommittedTransactionMACInput());
}

TEST(TransactionFailures, FailureEndsTheCommittedReaderIDOfTheTransaction)
{
    auto card = trackingEV2Card();
    (void)card->commitReaderID(REFERENCE_READER_ID);
    card->answer(DF_INS_WRITE_DATA, ByteVector(), SW2_PERMISSION_DENIED);
    EXPECT_ANY_THROW(card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN));

    // New card transaction : CommitReaderID is allowed (and needed) again
    EXPECT_NO_THROW((void)card->commitReaderID(REFERENCE_READER_ID));
    EXPECT_EQ(2U, card->count(DFEV2_INS_COMMIT_READERID));
}

TEST(TransactionFailures, HostSideValidationFailureKeepsTheTransaction)
{
    // Nothing reaches the card : its transaction is intact, and so is the host TMI
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    const auto frames = card->frameCount();

    EXPECT_THROW(card->credit(VALUE_FILE_NO, 0x80000000U, CM_PLAIN), LibLogicalAccessException);
    EXPECT_THROW(card->debit(VALUE_FILE_NO, 0x80000000U, CM_PLAIN), LibLogicalAccessException);
    EXPECT_THROW(card->limitedCredit(VALUE_FILE_NO, -1, CM_PLAIN), LibLogicalAccessException);
    EXPECT_THROW((void)card->commitReaderID(sequence(15, 0)), LibLogicalAccessException);

    EXPECT_EQ(frames, card->frameCount());
    EXPECT_EQ(trackedWrite(DATA_FILE_NO, 0), card->getTransactionMACInput());
}

TEST(TransactionFailures, FailureWithoutTrackingChangesNothing)
{
    auto card = EV2Card::create<DESFireEV2Chip>();
    card->answer(DF_INS_WRITE_DATA, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW(card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN));
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionFailures, DUOXRejectedCommandDiscardsTheTransactionInput)
{
    auto card = trackingDUOXCard();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_READ_DATA, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW((void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

// ----------------------------------------
// CommitTransaction / AbortTransaction outcomes
// ----------------------------------------

TEST(TransactionOutcomes, RejectedCommitIsNotConsideredCommitted)
{
    // e.g. 0x9D : TMCLimit reached, missing ReaderID on the card side, invalid signature key
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_COMMIT_TRANSACTION, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW((void)card->commitTransaction(true));

    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_THROW((void)card->verifyTransactionMAC(TransactionMACFileData{}), LibLogicalAccessException);
}

TEST(TransactionOutcomes, RejectedCommitKeepsThePreviousCommittedTransaction)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->commitTransaction(false);

    card->writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_COMMIT_TRANSACTION, ByteVector(), SW2_PERMISSION_DENIED);
    EXPECT_ANY_THROW((void)card->commitTransaction(false));

    EXPECT_TRUE(card->hasCommittedTransactionMACInput());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionOutcomes, CommitWithNoChangesIsNotAnError)
{
    for (bool returnCredential : {false, true})
    {
        auto card = trackingEV2Card();
        card->answer(DF_COMMIT_TRANSACTION, ByteVector(), SW2_NO_CHANGES);

        CommitTransactionResult result;
        ASSERT_NO_THROW(result = card->commitTransaction(returnCredential));

        EXPECT_TRUE(result.noChanges);
        EXPECT_EQ(CommitTransactionResult::Type::NoCredential, result.type);
        EXPECT_FALSE(card->hasCommittedTransactionMACInput());
        EXPECT_TRUE(card->isTransactionInputTrackingActive());
    }
}

TEST(TransactionOutcomes, SuccessfulCommitReportsChanges)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_FALSE(card->commitTransaction(false).noChanges);
}

TEST(TransactionOutcomes, DUOXCommitWithNoChangesIsNotAnError)
{
    auto card = trackingDUOXCard();
    card->answer(DF_COMMIT_TRANSACTION, ByteVector(), SW2_NO_CHANGES);

    CommitTransactionResult result;
    ASSERT_NO_THROW(result = card->commitTransaction(true));
    EXPECT_TRUE(result.noChanges);
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
}

TEST(TransactionOutcomes, CommitWithAnUnexpectedStatusFails)
{
    // 0xCA is not raised by the result checker : CommitTransaction itself must refuse it
    auto ev2 = trackingEV2Card();
    ev2->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    ev2->answer(DF_COMMIT_TRANSACTION, ByteVector(), SW2_COMMAND_INCOMPLETE);
    EXPECT_THROW((void)ev2->commitTransaction(true), LibLogicalAccessException);
    EXPECT_TRUE(ev2->getTransactionMACInput().empty());
    EXPECT_FALSE(ev2->hasCommittedTransactionMACInput());

    auto duox = trackingDUOXCard();
    duox->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    duox->answer(DF_COMMIT_TRANSACTION, ByteVector(), SW2_COMMAND_INCOMPLETE);
    EXPECT_THROW((void)duox->commitTransaction(true), LibLogicalAccessException);
    EXPECT_TRUE(duox->getTransactionMACInput().empty());
    EXPECT_FALSE(duox->hasCommittedTransactionMACInput());
}

TEST(TransactionOutcomes, MalformedCommitAnswerStillEndsTheTransaction)
{
    // The card committed (success status) : the TMI belongs to that transaction even if its answer is unusable
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_COMMIT_TRANSACTION, sequence(5, 0));

    EXPECT_THROW((void)card->commitTransaction(true), LibLogicalAccessException);
    EXPECT_TRUE(card->hasCommittedTransactionMACInput());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionOutcomes, TransportFailureDuringCommitIsNotConsideredCommitted)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->failTransport(DF_COMMIT_TRANSACTION);

    EXPECT_THROW((void)card->commitTransaction(true), std::runtime_error);
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionOutcomes, AbortWithNothingToAbortIsNotAnError)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_ABORT_TRANSACTION, ByteVector(), SW2_NO_CHANGES);

    EXPECT_NO_THROW(card->abortTransaction());
    EXPECT_TRUE(card->isTransactionInputTrackingActive());

    auto duox = trackingDUOXCard();
    duox->answer(DF_INS_ABORT_TRANSACTION, ByteVector(), SW2_NO_CHANGES);
    EXPECT_NO_THROW(duox->abortTransaction());
}

TEST(TransactionOutcomes, RejectedAbortStillDiscardsTheTransactionInput)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_ABORT_TRANSACTION, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW(card->abortTransaction());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionOutcomes, CommitAndAbortWorkWithoutTracking)
{
    // Transaction management belongs to the card : tracking is not required
    auto card = EV2Card::create<DESFireEV2Chip>();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_NO_THROW((void)card->commitTransaction(false));
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_NO_THROW(card->abortTransaction());

    EXPECT_EQ(1U, card->count(DF_COMMIT_TRANSACTION));
    EXPECT_EQ(1U, card->count(DF_INS_ABORT_TRANSACTION));
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
}

// ----------------------------------------
// CommitReaderID
// ----------------------------------------

TEST(TransactionReaderID, CommitReaderIDAfterSeveralCommandsGivesAVerifiableTransactionMAC)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_READ_DATA, REFERENCE_PAYLOAD);
    (void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->commitReaderID(REFERENCE_READER_ID);

    const TransactionCounter tmc = {0x02, 0x00, 0x00, 0x00};
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, card->getTransactionMACInput())));

    EXPECT_TRUE(card->verifyTransactionMAC(card->commitTransaction(true).mac));
}

TEST(TransactionReaderID, RequiredReaderIDBlocksTheCommitBeforeAnythingIsSent)
{
    auto card = trackingEV2Card();
    card->setTransactionReaderIDRequired(true);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    EXPECT_THROW((void)card->commitTransaction(true), LibLogicalAccessException);

    // Nothing sent : the card transaction and the host TMI are intact, CommitReaderID can still be executed
    EXPECT_EQ(0U, card->count(DF_COMMIT_TRANSACTION));
    EXPECT_EQ(trackedWrite(DATA_FILE_NO, 0), card->getTransactionMACInput());

    (void)card->commitReaderID(REFERENCE_READER_ID);
    EXPECT_NO_THROW((void)card->commitTransaction(false));
    EXPECT_EQ(1U, card->count(DF_COMMIT_TRANSACTION));
}

TEST(TransactionReaderID, RequirementAppliesToEveryTransaction)
{
    auto card = trackingEV2Card();
    card->setTransactionReaderIDRequired(true);
    (void)card->commitReaderID(REFERENCE_READER_ID);
    (void)card->commitTransaction(false);

    // The next transaction needs its own CommitReaderID
    EXPECT_THROW((void)card->commitTransaction(false), LibLogicalAccessException);

    (void)card->commitReaderID(REFERENCE_READER_ID);
    card->abortTransaction();
    EXPECT_THROW((void)card->commitTransaction(false), LibLogicalAccessException);
    EXPECT_EQ(1U, card->count(DF_COMMIT_TRANSACTION));
}

TEST(TransactionReaderID, ReaderIDNotRequiredByDefault)
{
    auto card = trackingEV2Card();
    EXPECT_FALSE(card->isTransactionReaderIDRequired());
    EXPECT_NO_THROW((void)card->commitTransaction(false));
}

TEST(TransactionReaderID, RequirementNeedsTrackingAndIsResetByConfigurationAndSelection)
{
    auto unconfigured = EV2Card::create<DESFireEV2Chip>();
    EXPECT_THROW(unconfigured->setTransactionReaderIDRequired(true), LibLogicalAccessException);

    auto card = trackingEV2Card();
    card->setTransactionReaderIDRequired(true);
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    EXPECT_FALSE(card->isTransactionReaderIDRequired());

    card->setTransactionReaderIDRequired(true);
    card->selectApplication(TEST_AID);
    EXPECT_FALSE(card->isTransactionReaderIDRequired());
    EXPECT_NO_THROW((void)card->commitTransaction(false));
}

TEST(TransactionReaderID, DUOXTransactionSignatureCanRequireTheReaderID)
{
    auto card = trackingDUOXCard();
    card->setTransactionReaderIDRequired(true);

    EXPECT_THROW((void)card->commitTransaction(true), LibLogicalAccessException);
    EXPECT_EQ(0U, card->count(DF_COMMIT_TRANSACTION));

    (void)card->commitReaderID(REFERENCE_READER_ID);
    card->answer(DF_COMMIT_TRANSACTION, sequence(TSIG_SIZE, 0x01));
    EXPECT_EQ(CommitTransactionResult::Type::Signature, card->commitTransaction(true).type);
}

TEST(TransactionReaderID, WithoutTrackingTheLibraryDoesNotLimitCommitReaderID)
{
    // Opt-in : without tracking, the card alone decides
    auto card = EV2Card::create<DESFireEV2Chip>();
    (void)card->commitReaderID(REFERENCE_READER_ID);
    EXPECT_NO_THROW((void)card->commitReaderID(REFERENCE_READER_ID));
    EXPECT_EQ(2U, card->count(DFEV2_INS_COMMIT_READERID));
}

TEST(TransactionReaderID, RejectedCommitReaderIDDiscardsTheTransactionInput)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DFEV2_INS_COMMIT_READERID, ByteVector(), SW2_PERMISSION_DENIED);

    EXPECT_ANY_THROW((void)card->commitReaderID(REFERENCE_READER_ID));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_NO_THROW((void)card->commitReaderID(REFERENCE_READER_ID)); // not counted as committed
}

// ----------------------------------------
// Application selection and implicit aborts
// ----------------------------------------

TEST(TransactionSelection, DUOXSelectApplicationResetsTheTransactionState)
{
    auto card = trackingDUOXCard();
    card->setTransactionReaderIDRequired(true);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    card->selectApplication(TEST_AID);

    EXPECT_EQ(1U, card->count(DF_INS_SELECT_APPLICATION));
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_FALSE(card->isTransactionReaderIDRequired());
}

TEST(TransactionSelection, ReselectingTheSameApplicationStartsANewTransaction)
{
    auto card = trackingDUOXCard();
    card->selectApplication(TEST_AID);
    card->configureTransactionSignature(TM_FILE_NO);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->commitTransaction(false);

    card->selectApplication(TEST_AID);

    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
}

template <typename Card, typename Chip>
void expectSelectionDoesNotEnableTracking(const char *generation)
{
    auto card = Card::template create<Chip>();
    card->selectApplication(TEST_AID);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    EXPECT_FALSE(card->isTransactionInputTrackingActive()) << generation;
    EXPECT_TRUE(card->getTransactionMACInput().empty()) << generation;
}

TEST(TransactionSelection, SelectionDoesNotEnableTracking)
{
    // Opt-in : selecting an application never turns tracking on by itself
    expectSelectionDoesNotEnableTracking<EV2Card, DESFireEV2Chip>("EV2");
    expectSelectionDoesNotEnableTracking<EV3Card, DESFireEV3Chip>("EV3");
    expectSelectionDoesNotEnableTracking<DUOXCard, DUOXChip>("DUOX");
}

TEST(TransactionSelection, FailedSelectionStillResetsTheTransactionState)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_SELECT_APPLICATION, ByteVector(), SW2_AID_NOT_FOUND);

    EXPECT_ANY_THROW(card->selectApplication(TEST_AID));
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());

    auto duox = trackingDUOXCard();
    duox->answer(DF_INS_SELECT_APPLICATION, ByteVector(), SW2_AID_NOT_FOUND);
    EXPECT_ANY_THROW(duox->selectApplication(TEST_AID));
    EXPECT_FALSE(duox->isTransactionInputTrackingActive());
}

TEST(TransactionSelection, EV3SelectionsResetTheTransactionState)
{
    auto card = EV3Card::create<DESFireEV3Chip>();
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->selectApplication(TEST_AID);
    EXPECT_FALSE(card->isTransactionInputTrackingActive());

    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->selectApplication(TEST_AID, TEST_AID + 1);
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
}

TEST(TransactionSelection, EV2TwoApplicationSelectionResetsTheTransactionState)
{
    auto card = trackingEV2Card();
    card->selectApplication(TEST_AID, TEST_AID + 1);
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
}

TEST(TransactionSelection, DUOXISOSelectFileResetsTheTransactionState)
{
    auto card = trackingDUOXCard();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    (void)card->isoSelectFile(ByteVector{0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01}, false);

    EXPECT_EQ(1U, card->count(ISO_INS_SELECT_FILE));
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionSelection, DeleteApplicationAndFormatResetTheTransactionState)
{
    auto card = trackingEV2Card();
    card->deleteApplication(TEST_AID);
    EXPECT_FALSE(card->isTransactionInputTrackingActive());

    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->erase();
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_EQ(1U, card->count(DF_INS_FORMAT_PICC));
}

TEST(TransactionSelection, DeletingTheTransactionMACFileDisablesTracking)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    card->deleteFile(DATA_FILE_NO + 1); // Another file : the transaction goes on
    EXPECT_TRUE(card->isTransactionInputTrackingActive());
    EXPECT_EQ(trackedWrite(DATA_FILE_NO, 0), card->getTransactionMACInput());

    card->deleteFile(TM_FILE_NO);
    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

// ----------------------------------------
// TMI exclusion file map (DUOX)
// ----------------------------------------

TEST(TransactionExclusion, ExcludedFilesAreNeitherReadNorWrittenIntoTheTMI)
{
    auto card = trackingDUOXCard();
    card->setTransactionMACInputExclusionFileMap((1U << 2) | (1U << 9)); // files 2 (byte 0 bit 2) and 9 (byte 1 bit 1)

    card->writeData(2, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_READ_DATA, REFERENCE_PAYLOAD);
    (void)card->readData(9, 0, 4, CM_PLAIN);
    EXPECT_TRUE(card->getTransactionMACInput().empty());

    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->writeData(8, 0, REFERENCE_PAYLOAD, CM_PLAIN);

    DESFireTransactionMACInput expected;
    expected.appendWriteData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD);
    expected.appendWriteData(8, 0, REFERENCE_PAYLOAD);
    EXPECT_EQ(expected.data(), card->getTransactionMACInput());
}

TEST(TransactionExclusion, BitMappingCoversEveryFileNumber)
{
    auto card = trackingDUOXCard();
    for (unsigned char fileNo = 0; fileNo < 32; ++fileNo)
    {
        if (fileNo == TM_FILE_NO)
            continue;
        card->setTransactionMACInputExclusionFileMap(1U << fileNo);
        for (unsigned char other = 0; other < 32; ++other)
        {
            if (other == TM_FILE_NO)
                continue;
            EXPECT_EQ(other != fileNo, card->shouldTrackTransactionInput(other))
                << "excluded " << static_cast<int>(fileNo) << " checked " << static_cast<int>(other);
        }
    }
}

TEST(TransactionExclusion, ExclusionAppliesToTransactionMACToo)
{
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->setTransactionMACInputExclusionFileMap(1U << DATA_FILE_NO);

    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionExclusion, ExclusionMapNeedsTrackingAndIsResetByConfigurationAndSelection)
{
    auto unconfigured = DUOXCard::create<DUOXChip>();
    EXPECT_THROW(unconfigured->setTransactionMACInputExclusionFileMap(1U), LibLogicalAccessException);

    auto card = trackingDUOXCard();
    card->setTransactionMACInputExclusionFileMap(1U << DATA_FILE_NO);
    card->configureTransactionSignature(TM_FILE_NO);
    EXPECT_TRUE(card->shouldTrackTransactionInput(DATA_FILE_NO));

    card->setTransactionMACInputExclusionFileMap(1U << DATA_FILE_NO);
    card->selectApplication(TEST_AID);
    card->configureTransactionSignature(TM_FILE_NO);
    EXPECT_TRUE(card->shouldTrackTransactionInput(DATA_FILE_NO));
}

// ----------------------------------------
// Opt-in : no cost and no extra card command without tracking
// ----------------------------------------

TEST(TransactionOptIn, RecordOperationsSendNoExtraCommandWithoutTracking)
{
    auto card = EV2Card::create<DESFireEV2Chip>();
    const auto record = sequence(16, 0x40);

    card->writeRecord(RECORD_FILE_NO, 0, record, CM_PLAIN);
    card->answer(DF_INS_READ_RECORDS, record);
    EXPECT_EQ(record, card->readRecords(RECORD_FILE_NO, 0, 1, CM_PLAIN));

    EXPECT_EQ(0U, card->count(DF_INS_GET_FILE_SETTINGS));
    EXPECT_EQ(2U, card->frameCount());
}

TEST(TransactionOptIn, ExcludedRecordFileSendsNoExtraCommand)
{
    auto card = trackingDUOXCard();
    card->setTransactionMACInputExclusionFileMap(1U << RECORD_FILE_NO);

    card->writeRecord(RECORD_FILE_NO, 0, sequence(16, 0), CM_PLAIN);
    EXPECT_EQ(0U, card->count(DF_INS_GET_FILE_SETTINGS));
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionOptIn, UntrackedOperationsSendExactlyOneCommand)
{
    auto card = EV2Card::create<DESFireEV2Chip>();
    card->answer(DF_INS_READ_DATA, REFERENCE_PAYLOAD);
    card->answer(DF_INS_GET_VALUE, {0x01, 0x00, 0x00, 0x00});

    (void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    (void)card->getValue(VALUE_FILE_NO, CM_PLAIN);
    card->credit(VALUE_FILE_NO, 1, CM_PLAIN);
    card->debit(VALUE_FILE_NO, 1, CM_PLAIN);
    card->limitedCredit(VALUE_FILE_NO, 1, CM_PLAIN);
    card->clearRecordFile(RECORD_FILE_NO);

    EXPECT_EQ(7U, card->frameCount());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

// ----------------------------------------
// Complete transactions (scripted end to end)
// ----------------------------------------

TEST(TransactionScenarios, AbortThenNewTransactionOnlyCountsTheSecondOne)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->abortTransaction();
    card->writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN);

    const TransactionCounter tmc = {0x03, 0x00, 0x00, 0x00};
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, trackedWrite(DATA_FILE_NO, 4))));

    EXPECT_TRUE(card->verifyTransactionMAC(card->commitTransaction(true).mac));
}

TEST(TransactionScenarios, FailedCommandThenNewTransactionOnlyCountsWhatFollows)
{
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_READ_DATA, ByteVector(), SW2_PERMISSION_DENIED);
    EXPECT_ANY_THROW((void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN));
    card->writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN);

    const TransactionCounter tmc = {0x04, 0x00, 0x00, 0x00};
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, trackedWrite(DATA_FILE_NO, 4))));

    EXPECT_TRUE(card->verifyTransactionMAC(card->commitTransaction(true).mac));
}

TEST(TransactionScenarios, ConsecutiveTransactionsAreVerifiedIndependently)
{
    auto card = trackingEV2Card();
    for (std::uint8_t counter = 1; counter <= 3; ++counter)
    {
        card->writeData(DATA_FILE_NO, counter, REFERENCE_PAYLOAD, CM_PLAIN);
        const TransactionCounter tmc = {counter, 0x00, 0x00, 0x00};
        card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, trackedWrite(DATA_FILE_NO, counter))));

        EXPECT_TRUE(card->verifyTransactionMAC(card->commitTransaction(true).mac)) << "transaction " << int(counter);
    }
}

TEST(TransactionScenarios, ReadOnlyTransactionIsCommittedAndVerified)
{
    auto card = trackingEV2Card();
    card->answer(DF_INS_READ_DATA, REFERENCE_PAYLOAD);
    card->answer(DF_INS_GET_VALUE, {0x0A, 0x00, 0x00, 0x00});
    (void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN);
    (void)card->getValue(VALUE_FILE_NO, CM_PLAIN);

    const TransactionCounter tmc = {0x07, 0x00, 0x00, 0x00};
    card->answer(DF_COMMIT_TRANSACTION, commitAnswer(tmc, cardTMV(tmc, card->getTransactionMACInput())));

    EXPECT_TRUE(card->verifyTransactionMAC(card->commitTransaction(true).mac));
}

TEST(TransactionFailures, UnusableAnswerAfterACardSuccessDiscardsTheTransactionInput)
{
    // The card executed ReadRecords (its TMI holds it) but the host cannot reproduce it : the host TMI is discarded
    auto card = trackingEV2Card();
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->answer(DF_INS_GET_FILE_SETTINGS, RECORD_FILE_SETTINGS);
    card->answer(DF_INS_READ_RECORDS, sequence(17, 0)); // not a whole number of 16 byte records

    EXPECT_THROW((void)card->readRecords(RECORD_FILE_NO, 0, 1, CM_PLAIN), LibLogicalAccessException);
    EXPECT_TRUE(card->getTransactionMACInput().empty());
}

TEST(TransactionFailures, FailedCommandEndsTheHostSession)
{
    // The card ends its authentication on an unsuccessful command : the host must not keep the session
    for (bool tracking : {false, true})
    {
        auto card = tracking ? trackingEV2Card() : EV2Card::create<DESFireEV2Chip>();
        auto crypto = std::dynamic_pointer_cast<DESFireChip>(card->getChip())->getCrypto();
        crypto->d_sessionKey = sequence(16, 0x5E);

        card->answer(DF_INS_READ_DATA, ByteVector(), SW2_PERMISSION_DENIED);
        EXPECT_ANY_THROW((void)card->readData(DATA_FILE_NO, 0, 4, CM_PLAIN));

        EXPECT_TRUE(crypto->d_sessionKey.empty()) << "tracking " << tracking;
    }
}

TEST(TransactionFailures, SuccessfulCommandKeepsTheHostSession)
{
    auto card = trackingEV2Card();
    auto crypto = std::dynamic_pointer_cast<DESFireChip>(card->getChip())->getCrypto();
    crypto->d_sessionKey = sequence(16, 0x5E);

    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_EQ(sequence(16, 0x5E), crypto->d_sessionKey);
}

TEST(TransactionTMCLimit, PlainChangeFileSettingsSendsTheLimitInClear)
{
    // Free Change access right (0xE) : the card only accepts the command in plain
    auto card = EV3Card::create<DESFireEV3Chip>();
    const DESFireAccessRights rights{AR_FREE, AR_NEVER, AR_NEVER, AR_FREE};

    card->changeFileSettings(TM_FILE_NO, CM_PLAIN, std::vector<DESFireAccessRights>{rights}, false, 0x01020304U,
                             false, false, false, false, false, rights, 0, 0, 0, 0, 0, 0, 0, 0, true);

    // FileNo, FileOption (plain | TMCLimit present), access rights, TMCLimit LSB first
    const ByteVector expected{TM_FILE_NO, 0x20, 0xFE, 0xEF, 0x04, 0x03, 0x02, 0x01};
    EXPECT_EQ(DF_INS_CHANGE_FILE_SETTINGS, card->lastFrame().ins);
    EXPECT_EQ(expected, card->lastFrame().data);
}

TEST(TransactionTMCLimit, PlainCommandAdvancesTheCommandCounterOnlyWithinASession)
{
    // The card counts every command of an EV2 session, plain ones included
    for (bool session : {false, true})
    {
        auto card = EV3Card::create<DESFireEV3Chip>();
        auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(
            std::dynamic_pointer_cast<DESFireChip>(card->getChip())->getCrypto());
        ASSERT_NE(nullptr, crypto);
        if (session)
            crypto->d_sessionKey = sequence(16, 0x5E);
        crypto->setCmdCtr(7);

        const DESFireAccessRights rights{AR_FREE, AR_NEVER, AR_NEVER, AR_FREE};
        card->changeFileSettings(TM_FILE_NO, CM_PLAIN, std::vector<DESFireAccessRights>{rights}, false, 9, false,
                                 false, false, false, false, rights, 0, 0, 0, 0, 0, 0, 0, 0, true);

        EXPECT_EQ(session ? 8 : 7, crypto->getCmdCtr()) << "session " << session;
    }
}

TEST(TransactionTMCLimit, SettingALimitDiscardsTheHostTMI)
{
    auto card = EV3Card::create<DESFireEV3Chip>();
    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    ASSERT_FALSE(card->getTransactionMACInput().empty());

    const DESFireAccessRights rights{AR_FREE, AR_NEVER, AR_NEVER, AR_FREE};
    card->changeFileSettings(TM_FILE_NO, CM_PLAIN, std::vector<DESFireAccessRights>{rights}, false, 9, false,
                             false, false, false, false, rights, 0, 0, 0, 0, 0, 0, 0, 0, true);

    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_TRUE(card->isTransactionInputTrackingActive());
}

TEST(TransactionOutcomes, Status0CIsNoChangesOnlyForCommitAndAbort)
{
    // Status codes are command specific : 0x0C only means "no changes" for CommitTransaction / AbortTransaction
    auto card = trackingEV2Card();
    card->answer(DF_INS_ABORT_TRANSACTION, ByteVector(), 0x0C);
    EXPECT_NO_THROW(card->abortTransaction());

    card->answer(DF_COMMIT_TRANSACTION, ByteVector(), 0x0C);
    EXPECT_TRUE(card->commitTransaction(true).noChanges);
}

// ----------------------------------------
// Tracking enabled / disabled : same card exchanges, host bookkeeping only with tracking
// ----------------------------------------

namespace
{

/** \brief Read, write and value operations, without the commit. */
template <typename Card>
void runTrackingIndependentOperations(Card &card)
{
    card.answer(DF_INS_READ_DATA, REFERENCE_PAYLOAD);
    card.answer(DF_INS_GET_VALUE, {0x0A, 0x00, 0x00, 0x00});

    EXPECT_EQ(REFERENCE_PAYLOAD, card.readData(DATA_FILE_NO, 0, 4, CM_PLAIN));
    card.writeData(DATA_FILE_NO, 4, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_EQ(10, card.getValue(VALUE_FILE_NO, CM_PLAIN));
    card.credit(VALUE_FILE_NO, 5, CM_PLAIN);
    card.debit(VALUE_FILE_NO, 2, CM_PLAIN);
    card.limitedCredit(VALUE_FILE_NO, 1, CM_PLAIN);
    (void)card.commitReaderID(REFERENCE_READER_ID);
}

} // namespace

TEST(TransactionOptIn, TrackingDoesNotChangeWhatIsSentToTheCard)
{
    auto tracked   = trackingEV2Card();
    auto untracked = EV2Card::create<DESFireEV2Chip>();

    runTrackingIndependentOperations(*tracked);
    runTrackingIndependentOperations(*untracked);

    // Both cards give the same answer : the TMV the card computes over the commands it executed
    const TransactionCounter tmc = {0x07, 0x00, 0x00, 0x00};
    const auto answer = commitAnswer(tmc, cardTMV(tmc, tracked->getTransactionMACInput()));
    tracked->answer(DF_COMMIT_TRANSACTION, answer);
    untracked->answer(DF_COMMIT_TRANSACTION, answer);

    const auto trackedResult   = tracked->commitTransaction(true);
    const auto untrackedResult = untracked->commitTransaction(true);

    // Identical APDUs, in the same order
    ASSERT_EQ(tracked->frameCount(), untracked->frameCount());
    for (std::size_t i = 0; i < tracked->frameCount(); ++i)
    {
        EXPECT_EQ(tracked->frames()[i].ins, untracked->frames()[i].ins) << "frame " << i;
        EXPECT_EQ(tracked->frames()[i].data, untracked->frames()[i].data) << "frame " << i;
    }

    // Both decode the card answer the same way
    ASSERT_EQ(CommitTransactionResult::Type::MAC, trackedResult.type);
    ASSERT_EQ(CommitTransactionResult::Type::MAC, untrackedResult.type);
    EXPECT_EQ(trackedResult.mac.tmc, untrackedResult.mac.tmc);
    EXPECT_EQ(trackedResult.mac.tmv, untrackedResult.mac.tmv);

    // Only the tracking host can check the card TMV against its own computation
    EXPECT_TRUE(tracked->verifyTransactionMAC(trackedResult.mac));
    EXPECT_FALSE(untracked->hasCommittedTransactionMACInput());
    EXPECT_THROW((void)untracked->verifyTransactionMAC(untrackedResult.mac), LibLogicalAccessException);
}

TEST(TransactionOptIn, UntrackedTransactionKeepsNoHostState)
{
    auto card = EV2Card::create<DESFireEV2Chip>();

    runTrackingIndependentOperations(*card);
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_FALSE(card->readerIDCommittedFlag());

    card->answer(DF_COMMIT_TRANSACTION, commitAnswer({0x01, 0x00, 0x00, 0x00}, TransactionMACValue{}));
    EXPECT_EQ(CommitTransactionResult::Type::MAC, card->commitTransaction(true).type);

    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
    EXPECT_FALSE(card->readerIDCommittedFlag());
}

TEST(TransactionOptIn, UntrackedFailuresAndSelectionsKeepNoHostState)
{
    auto card = EV2Card::create<DESFireEV2Chip>();

    card->answer(DF_INS_WRITE_DATA, ByteVector(), SW2_PERMISSION_DENIED);
    EXPECT_ANY_THROW(card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN));
    card->selectApplication(TEST_AID);
    card->abortTransaction();

    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_TRUE(card->getTransactionMACInput().empty());
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());

    // The card keeps working normally afterwards
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    EXPECT_NO_THROW((void)card->commitTransaction(false));
    EXPECT_EQ(5U, card->frameCount());
}

TEST(TransactionValueRange, OutOfRangeValuesAreRefusedBeforeSendingWithOrWithoutTracking)
{
    // Credit / Debit / LimitedCredit values go from 0x00000000 to 0x7FFFFFFF : the card rejects any other value
    for (bool tracking : {false, true})
    {
        auto card = tracking ? trackingEV2Card() : EV2Card::create<DESFireEV2Chip>();

        EXPECT_THROW(card->credit(VALUE_FILE_NO, 0x80000000U, CM_PLAIN), LibLogicalAccessException) << "tracking " << tracking;
        EXPECT_THROW(card->credit(VALUE_FILE_NO, 0xFFFFFFFFU, CM_PLAIN), LibLogicalAccessException) << "tracking " << tracking;
        EXPECT_THROW(card->debit(VALUE_FILE_NO, 0x80000000U, CM_PLAIN), LibLogicalAccessException) << "tracking " << tracking;
        EXPECT_THROW(card->debit(VALUE_FILE_NO, 0xFFFFFFFFU, CM_PLAIN), LibLogicalAccessException) << "tracking " << tracking;
        EXPECT_THROW(card->limitedCredit(VALUE_FILE_NO, -1, CM_PLAIN), LibLogicalAccessException) << "tracking " << tracking;
        EXPECT_THROW(card->limitedCredit(VALUE_FILE_NO, (std::numeric_limits<std::int32_t>::min)(), CM_PLAIN),
                     LibLogicalAccessException) << "tracking " << tracking;

        EXPECT_EQ(0U, card->frameCount()) << "tracking " << tracking;
    }
}

TEST(TransactionValueRange, BoundaryValuesAreSent)
{
    for (bool tracking : {false, true})
    {
        auto card = tracking ? trackingEV2Card() : EV2Card::create<DESFireEV2Chip>();

        card->credit(VALUE_FILE_NO, 0, CM_PLAIN);
        EXPECT_EQ((ByteVector{VALUE_FILE_NO, 0x00, 0x00, 0x00, 0x00}), card->lastFrame().data);
        card->debit(VALUE_FILE_NO, 0x7FFFFFFFU, CM_PLAIN);
        EXPECT_EQ((ByteVector{VALUE_FILE_NO, 0xFF, 0xFF, 0xFF, 0x7F}), card->lastFrame().data);
        card->limitedCredit(VALUE_FILE_NO, 0x7FFFFFFF, CM_PLAIN);
        EXPECT_EQ((ByteVector{VALUE_FILE_NO, 0xFF, 0xFF, 0xFF, 0x7F}), card->lastFrame().data);
        card->limitedCredit(VALUE_FILE_NO, 0, CM_PLAIN);

        EXPECT_EQ(4U, card->frameCount()) << "tracking " << tracking;
        EXPECT_EQ(tracking, !card->getTransactionMACInput().empty());
    }
}

TEST(TransactionValueRange, RefusalKeepsTheTransactionAndTheSession)
{
    // Nothing reaches the card : its transaction and authentication are intact, and so is the host state
    for (bool tracking : {false, true})
    {
        auto card = tracking ? trackingEV2Card() : EV2Card::create<DESFireEV2Chip>();
        auto crypto = std::dynamic_pointer_cast<DESFireChip>(card->getChip())->getCrypto();
        crypto->d_sessionKey = sequence(16, 0x5E);
        card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
        const auto tmi = card->getTransactionMACInput();

        EXPECT_THROW(card->limitedCredit(VALUE_FILE_NO, -1, CM_PLAIN), LibLogicalAccessException);

        EXPECT_EQ(sequence(16, 0x5E), crypto->d_sessionKey) << "tracking " << tracking;
        EXPECT_EQ(tmi, card->getTransactionMACInput()) << "tracking " << tracking;
        EXPECT_EQ(1U, card->frameCount()) << "tracking " << tracking;
    }
}

TEST(TransactionValueRange, ExcludedFilesAreCheckedToo)
{
    auto card = trackingDUOXCard();
    card->setTransactionMACInputExclusionFileMap(1U << VALUE_FILE_NO);

    EXPECT_THROW(card->credit(VALUE_FILE_NO, 0x80000000U, CM_PLAIN), LibLogicalAccessException);
    EXPECT_THROW(card->limitedCredit(VALUE_FILE_NO, -1, CM_PLAIN), LibLogicalAccessException);
    EXPECT_EQ(0U, card->frameCount());
}

TEST(TransactionReaderID, UntrackedCommitReaderIDDoesNotCountForALaterRequirement)
{
    // The requirement is a host check on the tracked transaction : an earlier untracked CommitReaderID is unknown to it
    auto card = EV2Card::create<DESFireEV2Chip>();
    (void)card->commitReaderID(REFERENCE_READER_ID);
    EXPECT_FALSE(card->readerIDCommittedFlag());

    card->configureTransactionMAC(REFERENCE_KEY, REFERENCE_UID, TM_FILE_NO);
    card->setTransactionReaderIDRequired(true);

    EXPECT_THROW((void)card->commitTransaction(true), LibLogicalAccessException);
    EXPECT_EQ(0U, card->count(DF_COMMIT_TRANSACTION));
}

TEST(TransactionSelection, SelectionResetsATransactionSignatureOnlyConfiguration)
{
    // Tracking active without any Transaction MAC key : the reset must still happen
    auto card = DUOXCard::create<DUOXChip>();
    card->configureTransactionSignature(TM_FILE_NO);
    card->setTransactionReaderIDRequired(true);
    card->writeData(DATA_FILE_NO, 0, REFERENCE_PAYLOAD, CM_PLAIN);
    card->onTransactionCommitted();
    ASSERT_TRUE(card->hasCommittedTransactionMACInput());

    card->selectApplication(TEST_AID);

    EXPECT_FALSE(card->isTransactionInputTrackingActive());
    EXPECT_FALSE(card->hasCommittedTransactionMACInput());
    EXPECT_FALSE(card->isTransactionReaderIDRequired());
}

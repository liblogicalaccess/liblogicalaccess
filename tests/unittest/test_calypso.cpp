#include <gtest/gtest.h>

#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsoaccessinfo.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsochip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsolocation.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/readers/iso7816/calypsosamkeystoragecontext.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/calypsoiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/calypsosamiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunit.hpp>
#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include "scripted_card.hpp"

using namespace logicalaccess;

// Most commands and answers of the cards are the ones of the tests of Eclipse Keyple:
// https://github.com/eclipse-keyple/keyple-card-calypso-java-lib
namespace
{
ByteVector hex(const std::string &data)
{
    return BufferHelper::fromHexString(data);
}

const std::string AID     = "315449432E49434131";
const std::string SELECT  = "00A4040009" + AID + "00";
const std::string SERIAL  = "0000000011223344";
const std::string REC_29B = "7111111111111111111111111111111111111111111111111111111111";

/// The answer to the selection of an application of a given type.
std::string fci(const std::string &type)
{
    return "6F238409" + AID + "A516BF0C13C708" + SERIAL + "53070A3C" + type + "05141001";
}

const std::string REVISION_2          = "02";
const std::string REVISION_3          = "20";
const std::string REVISION_3_EXTENDED = "28";
const std::string BASIC               = "98";

const std::string ATR_SAM_C1   = "3B3F9600805A4880C120501711223344829000";
const std::string ATR_SAM_S1D1 = "3B3F9600805A0180D002030411223344829000";

/// A card and a SAM, that both check what they receive.
class CalypsoTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        commands->setReaderCardAdapter(card);
        commands->setChip(chip);
        chip->setCommands(commands);

        samCommands->setReaderCardAdapter(sam);
        samCommands->setChip(samChip);
        samChip->setCommands(samCommands);
        samChip->setATR(hex(ATR_SAM_C1));
        context->setSAMChip(samChip);
        contexts->add(context);
        chip->setKeyStorageContextProvider(contexts);
    }

    void select(const std::string &type)
    {
        card->expect(SELECT, fci(type) + "9000");
        commands->selectApplication(hex(AID));
    }

    /// Open a session with a Prime revision 3.
    void open()
    {
        select(REVISION_3);
        sam->expect("8084000004", "C1C2C3C49000");
        card->expect("008A030104C1C2C3C400", "03049098003079009000");
        commands->openSecureSession(CalypsoKeyLevel::DEBIT);
    }

    /// The SAM starts the digest of the session of open().
    void expectDigestStart()
    {
        sam->expect("8014000008" + SERIAL, "9000");
        sam->expect("808A00FF0A30790304909800307900", "9000");
    }

    /// The digest ends and the card closes the session.
    void expectClose()
    {
        sam->expect("808E000004", "123456789000");
        card->expect("008E8000041234567800", "9ABCDEF09000");
        sam->expect("80820000049ABCDEF0", "9000");
    }

    std::shared_ptr<ScriptedCard> card = std::make_shared<ScriptedCard>();
    std::shared_ptr<ScriptedCard> sam  = std::make_shared<ScriptedCard>();
    std::shared_ptr<CalypsoChip> chip  = std::make_shared<CalypsoChip>();
    std::shared_ptr<CalypsoISO7816Commands> commands =
        std::make_shared<CalypsoISO7816Commands>();
    std::shared_ptr<CalypsoSAMChip> samChip = std::make_shared<CalypsoSAMChip>();
    std::shared_ptr<CalypsoSAMISO7816Commands> samCommands =
        std::make_shared<CalypsoSAMISO7816Commands>();
    std::shared_ptr<CalypsoSAMKeyStorageContext> context =
        std::make_shared<CalypsoSAMKeyStorageContext>();
    std::shared_ptr<KeyStorageContextRegistry> contexts =
        std::make_shared<KeyStorageContextRegistry>();
};
}

TEST_F(CalypsoTest, ApplicationInformations)
{
    EXPECT_THROW(commands->getApplication(), LibLogicalAccessException);
    select(REVISION_3_EXTENDED);
    const auto application = commands->getApplication();
    EXPECT_EQ(hex(AID), application.name);
    EXPECT_EQ(hex(SERIAL), application.serialNumber);
    EXPECT_EQ(hex("0A3C2805141001"), application.startupInfo);
    EXPECT_EQ(CalypsoProduct::PRIME_REVISION_3, application.product);
    EXPECT_TRUE(application.hasExtendedMode);
    EXPECT_FALSE(application.hasPIN || application.hasStoredValue || application.hasPKI);
    EXPECT_FALSE(application.invalidated);

    card->expect(SELECT, fci("21") + "6283");
    const auto invalidated = commands->selectApplication(hex(AID));
    EXPECT_TRUE(invalidated.invalidated);
    EXPECT_TRUE(invalidated.hasPIN);

    EXPECT_EQ(CalypsoProduct::PRIME_REVISION_2,
              CalypsoApplication::fromFCI(hex(fci(REVISION_2))).product);
    EXPECT_EQ(CalypsoProduct::LIGHT, CalypsoApplication::fromFCI(hex(fci("90"))).product);
    EXPECT_EQ(CalypsoProduct::BASIC, CalypsoApplication::fromFCI(hex(fci(BASIC))).product);

    card->expect(SELECT, "6A82");
    EXPECT_THROW(commands->selectApplication(hex(AID)), CardException);
    EXPECT_THROW(commands->getApplication(), LibLogicalAccessException);
}

TEST(test_calypso, BadApplicationInformations)
{
    EXPECT_THROW(CalypsoApplication::fromFCI({}), LibLogicalAccessException);
    EXPECT_THROW(CalypsoApplication::fromFCI(hex("6F0B8409" + AID)), LibLogicalAccessException);
    const auto data = hex(fci(REVISION_3));
    for (size_t size = 0; size < data.size(); ++size)
        EXPECT_THROW(CalypsoApplication::fromFCI(ByteVector(data.begin(), data.begin() + size)),
                     LibLogicalAccessException)
            << size;
}

TEST_F(CalypsoTest, FileProperties)
{
    select(REVISION_3);
    card->expect("00A4090002123400",
                 "85170001000000" "10100000" "00000000" "00777879616770003F009000");
    const auto directory = commands->selectFile(0x1234);
    EXPECT_EQ(CalypsoFileType::DIRECTORY, directory.type);
    EXPECT_EQ(0x3F00, directory.id);
    EXPECT_EQ(hex("10100000"), directory.accessConditions);

    card->expect("00CA00C000", "C028C106200107021D01C10620FF09011D04C106F1231004F3F4"
                               "C106F1241108F3F4C106F1251F09F3F49000");
    const auto files = commands->getFiles();
    ASSERT_EQ(5U, files.size());
    EXPECT_EQ(0x2001, files[0].id);
    EXPECT_EQ(7, files[0].shortId);
    EXPECT_EQ(CalypsoFileType::LINEAR, files[0].type);
    EXPECT_EQ(29, files[0].recordSize);
    EXPECT_EQ(1, files[0].recordsCount);
    EXPECT_EQ(CalypsoFileType::BINARY, files[1].type);
    EXPECT_EQ(0x1D04, files[1].recordSize);
    EXPECT_EQ(CalypsoFileType::COUNTERS, files[4].type);

    card->expect("00CA018500", "001122334455667788999000");
    EXPECT_EQ(hex("00112233445566778899"), commands->getTraceabilityInformation());
    card->expect("0084000008", "C1C2C3C4C5C6C7C89000");
    EXPECT_EQ(hex("C1C2C3C4C5C6C7C8"), commands->getChallenge());
}

TEST_F(CalypsoTest, FilesWithoutSession)
{
    select(REVISION_3);
    card->expect("00B2013C00", REC_29B + "9000");
    EXPECT_EQ(hex(REC_29B), commands->readRecord(7, 1));
    card->expect("00B2010D06", "0101110201229000");
    const auto records = commands->readRecords(1, 1, 6);
    ASSERT_EQ(2U, records.size());
    EXPECT_EQ(hex("11"), records.at(1));
    EXPECT_EQ(hex("22"), records.at(2));

    card->expect("00B0810001", "119000");
    EXPECT_EQ(hex("11"), commands->readBinary(1, 0, 1));
    // Over 255 the file is selected first, by reading a byte.
    card->expect("00B0810001", "119000");
    card->expect("00B0010001", "669000");
    EXPECT_EQ(hex("66"), commands->readBinary(1, 256, 1));
    card->expect("00D68100021122", "9000");
    commands->updateBinary(1, 0, hex("1122"));

    card->expect("00B2010C06", "0000010000029000");
    EXPECT_EQ(2U, commands->readCounter(1, 2));

    // Out of a session, an error doesn't cancel anything.
    card->expect("00B2013C00", "6A83");
    EXPECT_THROW(commands->readRecord(7, 1), CardException);
    EXPECT_THROW(commands->readRecord(31, 1), LibLogicalAccessException);

    // Truncated records
    card->expect("00B2010D00", "0102119000");
    EXPECT_THROW(commands->readRecords(1, 1), LibLogicalAccessException);
}

TEST_F(CalypsoTest, ContactCardGivesItsAnswerInTwoSteps)
{
    card->expect(SELECT, "6125");
    card->expect("00C0000025", fci(REVISION_3) + "9000");
    EXPECT_EQ(CalypsoProduct::PRIME_REVISION_3,
              commands->selectApplication(hex(AID)).product);
}

TEST_F(CalypsoTest, SessionSignsEveryExchange)
{
    open();
    EXPECT_TRUE(commands->isSecureSessionOpen());
    card->expect("00B2013C1D", REC_29B + "9000");
    EXPECT_EQ(hex(REC_29B), commands->readRecord(7, 1, 29));
    card->expect("00DC013C01AA", "9000");
    commands->updateRecord(7, 1, hex("AA"));
    card->expect("00E2004001BB", "9000");
    commands->appendRecord(8, hex("BB"));
    card->expect("003001080300006400", "0010BE9000");
    uint32_t value = 0;
    EXPECT_TRUE(commands->decreaseCounter(1, 1, 100, &value));
    EXPECT_EQ(4286U, value);
    card->expect("003A00080C01000001020000020300000300", "0100001102000022030000339000");
    const auto values = commands->increaseCounters(1, {{1, 1}, {2, 2}, {3, 3}});
    EXPECT_EQ((std::map<unsigned char, uint32_t>{{1, 0x11}, {2, 0x22}, {3, 0x33}}), values);

    expectDigestStart();
    sam->expect("808C00000500B2013C1D", "9000");
    sam->expect("808C00001F" + REC_29B + "9000", "9000");
    sam->expect("808C00000600DC013C01AA", "9000");
    sam->expect("808C0000029000", "9000");
    sam->expect("808C00000600E2004001BB", "9000");
    sam->expect("808C0000029000", "9000");
    // Without the length of the answer, as there is data
    sam->expect("808C0000080030010803000064", "9000");
    sam->expect("808C0000050010BE9000", "9000");
    sam->expect("808C000011003A00080C010000010200000203000003", "9000");
    sam->expect("808C00000E0100001102000022030000339000", "9000");
    expectClose();
    commands->closeSecureSession();
    EXPECT_FALSE(commands->isSecureSessionOpen());
}

TEST_F(CalypsoTest, SessionOpeningReadsARecord)
{
    select(REVISION_3);
    sam->expect("8084000004", "C1C2C3C49000");
    // The previous session isn't ratified.
    card->expect("008A0B3904C1C2C3C400", "030490980130791D" + REC_29B + "9000");
    const auto session = commands->openSecureSession(CalypsoKeyLevel::DEBIT, nullptr, 7, 1);
    EXPECT_EQ(hex(REC_29B), session.record);
    EXPECT_EQ(0x030490U, session.transactionCounter);
    EXPECT_FALSE(session.previousSessionRatified);
    EXPECT_FALSE(session.extendedMode);
    EXPECT_EQ(0x30, session.kif);
    EXPECT_EQ(0x79, session.kvc);
    EXPECT_THROW(commands->openSecureSession(CalypsoKeyLevel::DEBIT), LibLogicalAccessException);
    EXPECT_THROW(commands->selectApplication(hex(AID)), LibLogicalAccessException);

    sam->expect("8014000008" + SERIAL, "9000");
    sam->expect("808A00FF273079030490980130791D" + REC_29B, "9000");
    sam->expect("808E000004", "123456789000");
    // Ratified by the next command.
    card->expect("008E0000041234567800", "9ABCDEF09000");
    sam->expect("80820000049ABCDEF0", "9000");
    commands->closeSecureSession(false);
    card->expect("00B2000000", "6B00");
    commands->ratify();
}

TEST_F(CalypsoTest, ExtendedMode)
{
    select(REVISION_3_EXTENDED);
    sam->expect("8084000008", "C1C2C3C4C5C6C7C89000");
    card->expect("008A03020900C1C2C3C4C5C6C7C800", "C8C7C6C5C4C3C2C1023079009000");
    const auto session = commands->openSecureSession(CalypsoKeyLevel::DEBIT);
    EXPECT_TRUE(session.extendedMode);
    EXPECT_TRUE(session.previousSessionRatified);
    EXPECT_EQ(0xC8C7C6U, session.transactionCounter);

    sam->expect("8014000008" + SERIAL, "9000");
    sam->expect("808A02FF0E3079C8C7C6C5C4C3C2C102307900", "9000");
    sam->expect("808E000008", "11223344556677889000");
    card->expect("008E800008112233445566778800", "88776655443322119000");
    sam->expect("80820000088877665544332211", "9000");
    commands->closeSecureSession();
}

TEST_F(CalypsoTest, OldSAMUsesTheRegularMode)
{
    samChip->setATR(hex(ATR_SAM_S1D1));
    select(REVISION_3_EXTENDED);
    sam->expect("9484000004", "C1C2C3C49000");
    card->expect("008A030104C1C2C3C400", "03049098003079009000");
    EXPECT_FALSE(commands->openSecureSession(CalypsoKeyLevel::DEBIT).extendedMode);

    // It can only sign short answers: this one is refused, and the session cancelled.
    card->expect("00B2013C00", std::string(200, '1') + "9000");
    card->expect("008E000000", "9000");
    EXPECT_THROW(commands->readRecord(7, 1), LibLogicalAccessException);
    EXPECT_FALSE(commands->isSecureSessionOpen());
}

TEST_F(CalypsoTest, Revision2NeedsTheTypeOfItsKey)
{
    select(REVISION_2);
    sam->expect("8084000004", "C1C2C3C49000");
    card->expect("948A833804C1C2C3C400", "79030490989000");
    card->expect("948E000000", "9000");
    EXPECT_THROW(commands->openSecureSession(CalypsoKeyLevel::DEBIT, nullptr, 7),
                 LibLogicalAccessException);

    auto storage = std::make_shared<CalypsoSAMKeyStorage>();
    storage->setKIF(0x30);
    sam->expect("8084000004", "C1C2C3C49000");
    card->expect("948A8B3804C1C2C3C400", "79030490980000" + REC_29B + "9000");
    const auto session = commands->openSecureSession(CalypsoKeyLevel::DEBIT, storage, 7, 1);
    EXPECT_EQ(0x30, session.kif);
    EXPECT_EQ(0x79, session.kvc);
    EXPECT_EQ(0x030490U, session.transactionCounter);
    EXPECT_FALSE(session.previousSessionRatified);
    EXPECT_EQ(hex(REC_29B), session.record);
    card->expect("948E000000", "9000");
    commands->cancelSecureSession();
}

TEST_F(CalypsoTest, Revision1IsKnownByItsATR)
{
    chip->setATR(hex("3B6F0000805A08030300000011223344829000"));
    const auto application = commands->getApplication();
    EXPECT_EQ(CalypsoProduct::PRIME_REVISION_1, application.product);
    EXPECT_EQ(hex(SERIAL), application.serialNumber);
    card->expect("94B2013C1D", REC_29B + "9000");
    EXPECT_EQ(hex(REC_29B), commands->readRecord(7, 1, 29));

    auto storage = std::make_shared<CalypsoSAMKeyStorage>();
    storage->setKIF(0x30);
    storage->setKVC(0x79);
    sam->expect("8084000004", "C1C2C3C49000");
    card->expect("948A030004C1C2C3C400", "030490989000");
    const auto session = commands->openSecureSession(CalypsoKeyLevel::DEBIT, storage);
    EXPECT_EQ(0x79, session.kvc);
    // It doesn't give the new value of the counter.
    card->expect("9432010803000064", "6200");
    EXPECT_FALSE(commands->increaseCounter(1, 1, 100));

    sam->expect("8014000008" + SERIAL, "9000");
    sam->expect("808A00FF06307903049098", "9000");
    sam->expect("808C0000089432010803000064", "9000");
    sam->expect("808C0000026200", "9000");
    sam->expect("808E000004", "123456789000");
    // The value comes with the signature.
    card->expect("948E8000041234567800", "040022759ABCDEF09000");
    sam->expect("80820000049ABCDEF0", "9000");
    commands->closeSecureSession();
}

TEST_F(CalypsoTest, AnotherKeyIsRefused)
{
    auto storage = std::make_shared<CalypsoSAMKeyStorage>();
    storage->setKVC(0x78);
    select(REVISION_3);
    sam->expect("8084000004", "C1C2C3C49000");
    card->expect("008A030104C1C2C3C400", "03049098003079009000");
    card->expect("008E000000", "9000");
    EXPECT_THROW(commands->openSecureSession(CalypsoKeyLevel::DEBIT, storage),
                 LibLogicalAccessException);
    EXPECT_FALSE(commands->isSecureSessionOpen());
}

TEST_F(CalypsoTest, AnErrorCancelsTheSession)
{
    open();
    card->expect("00B2093C00", "6A83");
    card->expect("008E000000", "9000");
    EXPECT_THROW(commands->readRecord(7, 9), CardException);
    EXPECT_FALSE(commands->isSecureSessionOpen());
    EXPECT_THROW(commands->closeSecureSession(), LibLogicalAccessException);

    // The SAM doesn't have the key.
    open();
    sam->expect("8014000008" + SERIAL, "9000");
    sam->expect("808A00FF0A30790304909800307900", "6A83");
    card->expect("008E000000", "9000");
    EXPECT_THROW(commands->closeSecureSession(), CardException);
    EXPECT_FALSE(commands->isSecureSessionOpen());
}

TEST_F(CalypsoTest, WrongSignatures)
{
    // The card doesn't know the reader.
    open();
    expectDigestStart();
    sam->expect("808E000004", "123456789000");
    card->expect("008E8000041234567800", "6988");
    card->expect("008E000000", "6985");
    EXPECT_THROW(commands->closeSecureSession(), CardException);

    // The card isn't genuine, then the SAM doesn't answer.
    for (const std::string status : {"6988", "6985"})
    {
        open();
        expectDigestStart();
        sam->expect("808E000004", "123456789000");
        card->expect("008E8000041234567800", "9ABCDEF09000");
        sam->expect("80820000049ABCDEF0", status);
        try
        {
            commands->closeSecureSession();
            ADD_FAILURE() << "The signature is accepted.";
        }
        catch (const CardException &)
        {
            ADD_FAILURE() << "The changes seem not to be done.";
        }
        catch (const LibLogicalAccessException &)
        {
        }
        EXPECT_FALSE(commands->isSecureSessionOpen());
    }
}

TEST_F(CalypsoTest, SessionNeedsAConnectedSAM)
{
    select(REVISION_3);
    context->setSAMChip(nullptr);
    EXPECT_THROW(commands->openSecureSession(CalypsoKeyLevel::DEBIT), LibLogicalAccessException);
    auto other = std::make_shared<CalypsoSAMKeyStorage>();
    other->setContextName("other");
    EXPECT_THROW(commands->openSecureSession(CalypsoKeyLevel::DEBIT, other),
                 LibLogicalAccessException);
}

TEST_F(CalypsoTest, StorageService)
{
    const auto storage =
        std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    ASSERT_TRUE(storage);
    auto location = std::make_shared<CalypsoLocation>();
    location->aid = hex(AID);
    location->sfi = 1;

    card->expect(SELECT, fci(REVISION_3) + "9000");
    card->expect("00B2010C00", "11229000");
    card->expect("00B2020C00", "33449000");
    EXPECT_EQ(hex("112233"), storage->readData(location, nullptr, 3, CB_AUTOSWITCHAREA));

    auto access        = std::make_shared<CalypsoAccessInfo>();
    access->keyStorage = std::make_shared<CalypsoSAMKeyStorage>();
    access->level      = CalypsoKeyLevel::LOAD;
    card->expect(SELECT, fci(REVISION_3) + "9000");
    sam->expect("8084000004", "C1C2C3C49000");
    card->expect("008A020104C1C2C3C400", "03049098003079009000");
    card->expect("00DC010C02AABB", "9000");
    expectDigestStart();
    sam->expect("808C00000700DC010C02AABB", "9000");
    sam->expect("808C0000029000", "9000");
    expectClose();
    storage->writeData(location, access, nullptr, hex("AABB"), CB_DEFAULT);
    EXPECT_FALSE(commands->isSecureSessionOpen());

    location->aid.clear();
    card->expect("00B2010C00", "AABB9000");
    card->expect("00DC010C020000", "9000");
    storage->erase(location, nullptr);
}

TEST(test_calypso, SAMProducts)
{
    CalypsoSAMChip sam;
    sam.setATR(hex(ATR_SAM_C1));
    EXPECT_EQ(CalypsoSAMProduct::SAM_C1, sam.getProduct());
    EXPECT_EQ(hex("11223344"), sam.getChipIdentifier());
    EXPECT_EQ(0x80, sam.getClassByte());
    EXPECT_TRUE(sam.hasExtendedMode());

    sam.setATR(hex(ATR_SAM_S1D1));
    EXPECT_EQ(CalypsoSAMProduct::SAM_S1DX, sam.getProduct());
    EXPECT_EQ(0x94, sam.getClassByte());
    EXPECT_FALSE(sam.hasExtendedMode());

    // A real one
    sam.setATR(hex("3B3F9600805A2380E1083108AE0136DD829000"));
    EXPECT_EQ(CalypsoSAMProduct::SAM_S1E1, sam.getProduct());

    // The ATR of a card
    EXPECT_THROW(sam.setATR(hex("3B5F9600805A3F0608201223C42F0E8D829000")),
                 LibLogicalAccessException);
}

TEST(test_calypso, Serialization)
{
    CalypsoLocation location;
    location.aid    = hex(AID);
    location.sfi    = 7;
    location.record = 0;
    location.offset = 300;
    boost::property_tree::ptree tree;
    location.serialize(tree);
    CalypsoLocation otherLocation;
    EXPECT_FALSE(location == otherLocation);
    otherLocation.unSerialize(tree.get_child("CalypsoLocation"));
    EXPECT_TRUE(location == otherLocation);

    CalypsoAccessInfo access;
    access.level      = CalypsoKeyLevel::PERSONALIZATION;
    access.keyStorage = std::make_shared<CalypsoSAMKeyStorage>();
    access.keyStorage->setContextName("calypso");
    access.keyStorage->setKIF(0x21);
    access.keyStorage->setKVC(0x79);
    access.serialize(tree);
    CalypsoAccessInfo otherAccess;
    EXPECT_FALSE(access == otherAccess);
    otherAccess.unSerialize(tree.get_child("CalypsoAccessInfo"));
    EXPECT_TRUE(access == otherAccess);
    EXPECT_EQ(0x21, otherAccess.keyStorage->getKIF());
}

namespace
{
/// The reader of a SAM.
class SAMReader : public ISO7816ReaderUnit
{
  public:
    explicit SAMReader(std::shared_ptr<Chip> chip)
        : ISO7816ReaderUnit("Test")
        , chip_(chip)
    {
        d_readerUnitConfig = std::make_shared<ISO7816ReaderUnitConfiguration>();
    }
    bool waitInsertion(unsigned int) override { return true; }
    bool connect() override { return true; }
    void disconnect() override {}
    std::shared_ptr<Chip> getSingleChip() override { return chip_; }

  private:
    std::shared_ptr<Chip> chip_;
};

/// The reader of the cards, that uses SAMs.
class CardReader : public ISO7816ReaderUnit
{
  public:
    CardReader()
        : ISO7816ReaderUnit("Test")
    {
        d_readerUnitConfig = std::make_shared<ISO7816ReaderUnitConfiguration>();
    }
    void add(std::shared_ptr<SAMReaderKeyStorageContext> context, std::shared_ptr<Chip> sam)
    {
        context->setCheckSAMReaderIsAvailable(false);
        context->setSAMReaderUnit(std::make_shared<SAMReader>(sam));
        getConfiguration()->getKeyStorageContexts()->add(context);
    }
};
}

TEST(test_calypso, ReaderConnectsTheSAM)
{
    const auto sam     = std::make_shared<CalypsoSAMChip>();
    const auto context = std::make_shared<CalypsoSAMKeyStorageContext>();
    CardReader reader;
    reader.add(context, sam);
    EXPECT_TRUE(reader.connectToReader());
    EXPECT_EQ(sam, context->getSAMChip());
    // It isn't a NXP SAM.
    EXPECT_EQ(nullptr, reader.getSAMChip());
    // There is nothing to unlock when it reconnects.
    EXPECT_TRUE(context->getSAMReaderUnit()->reconnect(0));

    reader.disconnectFromReader();
    EXPECT_FALSE(context->isOpen());
    EXPECT_TRUE(reader.connectToReader());
    EXPECT_TRUE(context->isOpen());
}

TEST(test_calypso, SAMsAreNotMixed)
{
    CardReader calypso;
    calypso.add(std::make_shared<CalypsoSAMKeyStorageContext>(), std::make_shared<SAMAV2Chip>());
    EXPECT_THROW(calypso.connectToReader(), LibLogicalAccessException);

    CardReader nxp;
    nxp.add(std::make_shared<SAMKeyStorageContext>(), std::make_shared<CalypsoSAMChip>());
    EXPECT_THROW(nxp.connectToReader(), LibLogicalAccessException);
    EXPECT_EQ(nullptr, nxp.getSAMChip());
}

TEST(test_calypso, SAMContextIsSavedWithTheReader)
{
    KeyStorageContextRegistry contexts;
    const auto context = std::make_shared<CalypsoSAMKeyStorageContext>("calypso");
    context->setSAMReaderName("SAM reader");
    context->setAutoConnectToSAMReader(false);
    contexts.add(context);
    boost::property_tree::ptree tree;
    contexts.serialize(tree);

    KeyStorageContextRegistry loaded;
    loaded.unSerialize(tree.get_child(contexts.getDefaultXmlNodeName()));
    const auto other = std::dynamic_pointer_cast<CalypsoSAMKeyStorageContext>(
        loaded.getKeyStorageContext(KST_CALYPSO_SAM, "calypso"));
    ASSERT_TRUE(other);
    EXPECT_EQ("SAM reader", other->getSAMReaderName());
    EXPECT_FALSE(other->getAutoConnectToSAMReader());
    EXPECT_TRUE(other->getCheckSAMReaderIsAvailable());
    EXPECT_TRUE(other->isRequired());
}

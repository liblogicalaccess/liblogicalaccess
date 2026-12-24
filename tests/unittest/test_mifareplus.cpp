#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>

#include <boost/property_tree/ptree.hpp>

#include <openssl/evp.h>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/cards/readercardadapter.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL0Commands.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL1Chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL3Chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl1commands.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl1storagecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3accessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3commands.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3storagecardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/mifareplusiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{

/// AES-128-CBC without padding, directly from OpenSSL: the simulated card does not share
/// code with the library.
ByteVector aes(const ByteVector &key, const ByteVector &iv, const ByteVector &in,
               bool encrypt)
{
    ByteVector out(in.size() + 16);
    int length = 0;
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(
        EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    EVP_CipherInit_ex(context.get(), EVP_aes_128_cbc(), nullptr, key.data(), iv.data(),
                      encrypt ? 1 : 0);
    EVP_CIPHER_CTX_set_padding(context.get(), 0);
    EVP_CipherUpdate(context.get(), out.data(), &length, in.data(),
                     static_cast<int>(in.size()));
    out.resize(static_cast<size_t>(length));
    return out;
}

const ByteVector NULL_IV(16, 0x00);

/// AES-CMAC (RFC 4493).
ByteVector cmac(const ByteVector &key, ByteVector message)
{
    auto doubled = [](const ByteVector &in) {
        ByteVector out(16);
        for (size_t i = 0; i < 16; ++i)
            out[i] = static_cast<uint8_t>((in[i] << 1) | (i < 15 ? in[i + 1] >> 7 : 0));
        if (in[0] & 0x80)
            out[15] ^= 0x87;
        return out;
    };
    ByteVector subkey = doubled(aes(key, NULL_IV, ByteVector(16, 0x00), true));
    if (message.empty() || message.size() % 16 != 0)
    {
        subkey = doubled(subkey);
        message.push_back(0x80);
        message.resize((message.size() + 15) / 16 * 16, 0x00);
    }
    for (size_t i = 0; i < 16; ++i)
        message[message.size() - 16 + i] ^= subkey[i];
    const ByteVector out = aes(key, NULL_IV, message, true);
    return ByteVector(out.end() - 16, out.end());
}

int trailerOf(int block)
{
    return block < 128 ? block / 4 * 4 + 3 : block / 16 * 16 + 15;
}

int sectorOf(int block)
{
    return block < 128 ? block / 4 : 32 + (block - 128) / 16;
}

/// A Mifare Plus in security level 3, written from the published protocol descriptions.
class FakeSL3Card
{
  public:
    explicit FakeSL3Card(int sectors)
    {
        const int blocks = sectors <= 32 ? sectors * 4 : 128 + (sectors - 32) * 16;
        for (int i = 0; i < blocks; ++i)
            memory[i] = ByteVector(16, static_cast<uint8_t>(i));
        for (int i = 0; i < blocks; ++i)
            memory[trailerOf(i)] = {0, 0, 0, 0, 0, 0x0F, 0xFF, 0x07,
                                    0x80, 0x69, 0, 0, 0, 0, 0, 0};
        for (int i = 0; i < sectors * 2; ++i)
            memory[0x4000 + i] = ByteVector(16, 0xFF);
    }

    ByteVector operator()(const ByteVector &command)
    {
        ByteVector answer = handle(command);
        if (corruptAnswerMac && answer.size() >= 9 && !handshake_)
            answer.back() ^= 0x01;
        if (appendStatusWord)
        {
            answer.push_back(0x90);
            answer.push_back(0x00);
        }
        return answer;
    }

    std::map<int, ByteVector> memory;
    bool corruptAnswerMac = false;
    bool appendStatusWord = false;
    int writes            = 0;

  private:
    ByteVector counters() const
    {
        return {static_cast<uint8_t>(reads_ & 0xFF), static_cast<uint8_t>(reads_ >> 8),
                static_cast<uint8_t>(writes_ & 0xFF), static_cast<uint8_t>(writes_ >> 8)};
    }

    ByteVector iv(bool command) const
    {
        ByteVector result;
        if (command)
            result = ti_;
        for (int i = 0; i < 3; ++i)
        {
            const ByteVector c = counters();
            result.insert(result.end(), c.begin(), c.end());
        }
        if (!command)
            result.insert(result.end(), ti_.begin(), ti_.end());
        return result;
    }

    ByteVector mac(uint8_t code, uint16_t counter, const ByteVector &payload) const
    {
        ByteVector input = {code, static_cast<uint8_t>(counter & 0xFF),
                            static_cast<uint8_t>(counter >> 8)};
        input.insert(input.end(), ti_.begin(), ti_.end());
        input.insert(input.end(), payload.begin(), payload.end());
        const ByteVector full = cmac(kmac_, input);
        ByteVector result;
        for (size_t i = 1; i < 16; i += 2)
            result.push_back(full[i]);
        return result;
    }

    ByteVector sessionKey(int plain, int combined, uint8_t constant) const
    {
        ByteVector base(16);
        for (int i = 0; i < 5; ++i)
        {
            base[i]      = a_[plain + i];
            base[5 + i]  = b_[plain + i];
            base[10 + i] = a_[combined + i] ^ b_[combined + i];
        }
        base[15] = constant;
        return aes(key_, NULL_IV, base, true);
    }

    ByteVector handle(const ByteVector &command)
    {
        const bool wasHandshake = handshake_;
        handshake_              = false;
        switch (command.at(0))
        {
        case 0x70:
        case 0x76: return startAuthentication(command);
        case 0x72:
            handshake_ = wasHandshake;
            return finishAuthentication(command);
        case 0x31:
        case 0x33: return read(command);
        case 0xA1:
        case 0xA3: return write(command);
        default: return {0x0B};
        }
    }

    ByteVector startAuthentication(const ByteVector &command)
    {
        first_              = command[0] == 0x70;
        const int keyNumber = command.at(1) | (command.at(2) << 8);
        if (keyNumber < 0x4000 || !memory.count(keyNumber))
            return {0x09};
        if (!first_ && !authenticated_)
            return {0x0B};
        authenticated_ = false;
        handshake_     = true;
        sector_        = (keyNumber - 0x4000) / 2;
        keyB_          = (keyNumber & 1) != 0;
        key_           = memory[keyNumber];
        b_.assign(16, 0x00);
        for (size_t i = 0; i < 16; ++i)
            b_[i] = static_cast<uint8_t>(0xB0 + i + ++sessions_);
        ByteVector answer          = {0x90};
        const ByteVector encrypted = aes(key_, first_ ? NULL_IV : iv(false), b_, true);
        answer.insert(answer.end(), encrypted.begin(), encrypted.end());
        return answer;
    }

    ByteVector finishAuthentication(const ByteVector &command)
    {
        if (!handshake_)
            return {0x0B};
        if (command.size() != 33)
            return {0x0C};
        const ByteVector plain = aes(key_, first_ ? NULL_IV : iv(true),
                                     ByteVector(command.begin() + 1, command.end()), false);
        a_.assign(plain.begin(), plain.begin() + 16);
        ByteVector expected(b_.begin() + 1, b_.end());
        expected.push_back(b_[0]);
        if (!std::equal(expected.begin(), expected.end(), plain.begin() + 16))
        {
            handshake_ = false;
            return {0x06};
        }
        ByteVector rotated(a_.begin() + 1, a_.end());
        rotated.push_back(a_[0]);
        const ByteVector answerIv = first_ ? NULL_IV : iv(false);
        ByteVector data;
        if (first_)
        {
            ti_     = {0x11, 0x22, 0x33, static_cast<uint8_t>(sessions_)};
            reads_  = 0;
            writes_ = 0;
            data    = ti_;
        }
        data.insert(data.end(), rotated.begin(), rotated.end());
        if (first_)
            data.resize(32, 0x00);
        kenc_          = sessionKey(11, 4, 0x11);
        kmac_          = sessionKey(7, 0, 0x22);
        authenticated_ = true;
        ByteVector answer          = {0x90};
        const ByteVector encrypted = aes(key_, answerIv, data, true);
        answer.insert(answer.end(), encrypted.begin(), encrypted.end());
        return answer;
    }

    ByteVector fail(uint8_t status)
    {
        authenticated_ = false;
        return {status};
    }

    ByteVector read(const ByteVector &command)
    {
        if (!authenticated_)
            return {0x0B};
        if (command.size() != 12)
            return fail(0x0C);
        const ByteVector payload(command.begin() + 1, command.begin() + 4);
        if (mac(command[0], reads_, payload) !=
            ByteVector(command.begin() + 4, command.end()))
            return fail(0x08);
        const int block = command[1] | (command[2] << 8);
        ByteVector data;
        for (int i = block; i < block + command[3]; ++i)
        {
            if (i >= 0x4000 || !memory.count(i) || sectorOf(i) != sector_)
                return fail(0x06);
            data.insert(data.end(), memory[i].begin(), memory[i].end());
        }
        ++reads_;
        if (command[0] == 0x31)
            data = aes(kenc_, iv(false), data, true);
        ByteVector macInput = payload;
        macInput.insert(macInput.end(), data.begin(), data.end());
        const ByteVector answerMac = mac(0x90, reads_, macInput);
        ByteVector answer          = {0x90};
        answer.insert(answer.end(), data.begin(), data.end());
        answer.insert(answer.end(), answerMac.begin(), answerMac.end());
        return answer;
    }

    ByteVector write(const ByteVector &command)
    {
        ++writes;
        if (!authenticated_)
            return {0x0B};
        if (command.size() != 27)
            return fail(0x0C);
        const ByteVector payload(command.begin() + 1, command.begin() + 19);
        if (mac(command[0], writes_, payload) !=
            ByteVector(command.begin() + 19, command.end()))
            return fail(0x08);
        const int block = command[1] | (command[2] << 8);
        const int sector = block >= 0x4000 ? (block - 0x4000) / 2 : sectorOf(block);
        if (!memory.count(block) || sector != sector_ || !mayWrite(block))
            return fail(0x06);
        ByteVector data(command.begin() + 3, command.begin() + 19);
        if (command[0] == 0xA1)
            data = aes(kenc_, iv(true), data, false);
        memory[block] = data;
        ++writes_;
        const ByteVector answerMac = mac(0x90, writes_, {});
        ByteVector answer          = {0x90};
        answer.insert(answer.end(), answerMac.begin(), answerMac.end());
        return answer;
    }

    /// The access conditions of the trailer, for the configurations the tests use.
    bool mayWrite(int block)
    {
        const int firstBlock = sector_ < 32 ? sector_ * 4 : 128 + (sector_ - 32) * 16;
        const ByteVector &trailer = memory[trailerOf(firstBlock)];
        int group = 3;
        if (block < 0x4000 && block != trailerOf(block))
            group = sector_ < 32 ? block - firstBlock : (block - firstBlock) / 5;
        const int condition = (((trailer[7] >> (4 + group)) & 1) << 2) |
                              (((trailer[8] >> group) & 1) << 1) |
                              ((trailer[8] >> (4 + group)) & 1);
        if (group == 3)
            return keyB_ ? condition == 3 : condition == 1;
        return condition == 0 || (keyB_ && condition == 4);
    }

    ByteVector key_, a_, b_, ti_, kenc_, kmac_;
    uint16_t reads_ = 0, writes_ = 0;
    int sector_ = -1, sessions_ = 0;
    bool keyB_ = false, first_ = true, handshake_ = false, authenticated_ = false;
};

struct Bench
{
    explicit Bench(int sectors)
        : card(std::make_shared<FakeSL3Card>(sectors))
        , chip(std::make_shared<MifarePlusSL3Chip>(sectors == 32))
        , commands(std::make_shared<MifarePlusSL3Commands_NEW>())
    {
        auto device = card;
        transport   = std::make_shared<FakeDataTransport>(
            [device](const ByteVector &command) { return (*device)(command); });
        auto adapter = std::make_shared<ReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<MifarePlusISO7816ResultChecker>());
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);
        storage = std::dynamic_pointer_cast<StorageCardService>(
            chip->getService(CST_STORAGE));
    }

    std::shared_ptr<FakeSL3Card> card;
    std::shared_ptr<MifarePlusSL3Chip> chip;
    std::shared_ptr<MifarePlusSL3Commands_NEW> commands;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<StorageCardService> storage;
};

std::shared_ptr<AES128Key> defaultKey()
{
    return std::make_shared<AES128Key>(ByteVector(16, 0xFF));
}

std::shared_ptr<MifareLocation> at(int sector, int block, int byte = 0)
{
    auto location    = std::make_shared<MifareLocation>();
    location->sector = sector;
    location->block  = block;
    location->byte_  = byte;
    return location;
}

} // namespace

TEST(MifarePlusFakeCard, CmacMatchesRfc4493)
{
    const ByteVector key = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
                            0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const ByteVector message = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
                                0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    const ByteVector empty = {0xbb, 0x1d, 0x69, 0x29, 0xe9, 0x59, 0x37, 0x28,
                              0x7f, 0xa3, 0x7d, 0x12, 0x9b, 0x75, 0x67, 0x46};
    const ByteVector full = {0x07, 0x0a, 0x16, 0xb4, 0x6b, 0x4d, 0x41, 0x44,
                             0xf7, 0x9b, 0xdd, 0x9d, 0xd0, 0x4a, 0x28, 0x7c};
    EXPECT_EQ(empty, cmac(key, {}));
    EXPECT_EQ(full, cmac(key, message));
}

class MifarePlusSL3Blocks : public ::testing::TestWithParam<bool>
{
};

TEST_P(MifarePlusSL3Blocks, ReadsAndWritesKeepTheCountersInSync)
{
    Bench s(32);
    ASSERT_TRUE(s.commands->authenticate(1, defaultKey(), KT_KEY_A));
    for (uint8_t i = 0; i < 3; ++i)
    {
        const ByteVector data(16, static_cast<uint8_t>(0xC0 + i));
        s.commands->writeBlock(4, data, GetParam());
        EXPECT_EQ(data, s.card->memory[4]);
        EXPECT_EQ(data, s.commands->readBlocks(4, 1, GetParam()));
    }
    ByteVector expected = s.card->memory[4];
    expected.insert(expected.end(), 16, 0x05);
    expected.insert(expected.end(), 16, 0x06);
    EXPECT_EQ(expected, s.commands->readBlocks(4, 3, GetParam()));
}

INSTANTIATE_TEST_SUITE_P(EncryptedAndPlain, MifarePlusSL3Blocks, ::testing::Bool());

TEST(MifarePlusSL3, PlainReadDoesNotWrite)
{
    Bench s(32);
    ASSERT_TRUE(s.commands->authenticate(1, defaultKey(), KT_KEY_A));
    EXPECT_EQ(ByteVector(16, 0x05), s.commands->readBinaryPlain(5, 16));
    EXPECT_EQ(0, s.card->writes);
}

TEST(MifarePlusSL3, FollowingAuthenticationContinuesTheSession)
{
    Bench s(32);
    ASSERT_TRUE(s.commands->authenticate(1, defaultKey(), KT_KEY_A));
    s.commands->readBlocks(4, 1);
    s.commands->writeBlock(4, ByteVector(16, 0xAB));
    ASSERT_TRUE(s.commands->followingAuthenticate(2, defaultKey(), KT_KEY_B));
    EXPECT_EQ(ByteVector(16, 0x08), s.commands->readBlocks(8, 1));
}

TEST(MifarePlusSL3, WrongKeyIsRefused)
{
    Bench s(32);
    auto wrong = std::make_shared<AES128Key>(ByteVector(16, 0x01));
    EXPECT_THROW(s.commands->authenticate(1, wrong, KT_KEY_A), CardException);
    EXPECT_THROW(s.commands->readBlocks(4, 1), LibLogicalAccessException);
}

TEST(MifarePlusSL3, WrongAnswerMacEndsTheSession)
{
    Bench s(32);
    ASSERT_TRUE(s.commands->authenticate(1, defaultKey(), KT_KEY_A));
    s.card->corruptAnswerMac = true;
    EXPECT_THROW(s.commands->readBlocks(4, 1), CardException);
    s.card->corruptAnswerMac = false;
    EXPECT_THROW(s.commands->readBlocks(4, 1), LibLogicalAccessException);
}

TEST(MifarePlusSL3, KeysAreNeverSentInPlain)
{
    Bench s(32);
    ASSERT_TRUE(s.commands->authenticate(1, defaultKey(), KT_KEY_A));
    EXPECT_THROW(s.commands->writeBlock(0x4002, ByteVector(16, 0x00), false),
                 std::invalid_argument);
    EXPECT_EQ(0, s.card->writes);
}

TEST(MifarePlusSL3, AcceptsAnAppendedStatusWord)
{
    Bench s(32);
    s.card->appendStatusWord = true;
    ASSERT_TRUE(s.commands->authenticate(1, defaultKey(), KT_KEY_A));
    EXPECT_EQ(ByteVector(16, 0x04), s.commands->readBlocks(4, 1));
}

TEST(MifarePlusSL3Storage, WritesAcrossSectorsAndKeepsTheOtherBytes)
{
    Bench s(40);
    // Sector 31 has 3 data blocks, sector 32 has 15.
    const ByteVector data(40, 0xEE);
    s.storage->writeData(at(31, 1, 4), nullptr, nullptr, data, CB_AUTOSWITCHAREA);
    EXPECT_EQ(data, s.storage->readData(at(31, 1, 4), nullptr, 40, CB_AUTOSWITCHAREA));

    ByteVector first(16, 0xEE);
    std::fill(first.begin(), first.begin() + 4, static_cast<uint8_t>(125));
    EXPECT_EQ(first, s.card->memory[125]);
    EXPECT_EQ(ByteVector(16, 0xEE), s.card->memory[126]);
    ByteVector last(16, 128);
    std::fill(last.begin(), last.begin() + 12, static_cast<uint8_t>(0xEE));
    EXPECT_EQ(last, s.card->memory[128]);
}

TEST(MifarePlusSL3Storage, RefusesWhatWouldDamageTheCard)
{
    Bench s(32);
    const ByteVector block(16, 0x00);
    EXPECT_THROW(s.storage->writeData(at(0, 0), nullptr, nullptr, block, CB_DEFAULT),
                 std::invalid_argument);
    EXPECT_THROW(s.storage->writeData(at(1, 3), nullptr, nullptr, block, CB_DEFAULT),
                 std::invalid_argument);
    EXPECT_THROW(s.storage->writeData(at(1, 2), nullptr, nullptr, ByteVector(17, 0x00),
                                      CB_DEFAULT),
                 std::invalid_argument);
    EXPECT_THROW(s.storage->writeData(at(31, 2), nullptr, nullptr, ByteVector(17, 0x00),
                                      CB_AUTOSWITCHAREA),
                 std::invalid_argument);
    EXPECT_EQ(0, s.card->writes);
}

TEST(MifarePlusSL3Storage, ChangesKeysAndAccessBits)
{
    for (const int sector : {5, 33})
    {
        Bench s(40);
        auto wanted  = std::make_shared<MifarePlusSL3AccessInfo>();
        wanted->keyA = std::make_shared<AES128Key>(ByteVector(16, 0xA1));
        wanted->keyB = std::make_shared<AES128Key>(ByteVector(16, 0xB2));
        wanted->sab.setAReadBWriteConfiguration();
        wanted->gpb = 0x42;

        const ByteVector data(16, 0x77);
        s.storage->writeData(at(sector, 0), nullptr, wanted, data, CB_DEFAULT);
        EXPECT_EQ(ByteVector(16, 0xA1), s.card->memory[0x4000 + 2 * sector]);
        EXPECT_EQ(ByteVector(16, 0xB2), s.card->memory[0x4001 + 2 * sector]);
        const ByteVector trailer = s.storage->readDataHeader(at(sector, 0), wanted);
        EXPECT_EQ(0x0F, trailer[5]);
        EXPECT_EQ(wanted->sab.toArray(),
                  ByteVector(trailer.begin() + 6, trailer.begin() + 9));
        EXPECT_EQ(0x42, trailer[9]);

        // Key A reads, key B writes.
        EXPECT_EQ(data, s.storage->readData(at(sector, 0), wanted, 16, CB_DEFAULT));
        s.storage->erase(at(sector, 0), wanted);
        EXPECT_EQ(ByteVector(16, 0x00),
                  s.storage->readData(at(sector, 0), wanted, 16, CB_DEFAULT));
        wanted->keyB->clear();
        EXPECT_THROW(
            s.storage->writeData(at(sector, 0), wanted, nullptr, data, CB_DEFAULT),
            CardException);
    }
}

TEST(MifarePlusSL3Chip, SizeAndLocations)
{
    MifarePlusSL3Chip chip2k(true), chip4k(false);
    EXPECT_EQ("MifarePlus_SL3_2K", chip2k.getCardType());
    EXPECT_EQ("MifarePlus_SL3_4K", chip4k.getCardType());
    EXPECT_EQ(32u, chip2k.getRootLocationNode()->getChildrens().size());
    const auto sectors = chip4k.getRootLocationNode()->getChildrens();
    ASSERT_EQ(40u, sectors.size());
    EXPECT_EQ(3u, sectors[31]->getChildrens().size());
    EXPECT_EQ(15u, sectors[32]->getChildrens().size());
}

TEST(MifarePlusChip, KeyNumbers)
{
    EXPECT_EQ(0x4000, MifarePlusChip::key_number_from_sector(0, KT_KEY_A));
    EXPECT_EQ(0x404F, MifarePlusChip::key_number_from_sector(39, KT_KEY_B));
    EXPECT_THROW(MifarePlusChip::key_number_from_sector(40, KT_KEY_A),
                 std::invalid_argument);
}

TEST(MifarePlusSL3AccessInfo, XmlRoundTrip)
{
    MifarePlusSL3AccessInfo original;
    original.generateInfos();
    original.gpb = 0x69;
    boost::property_tree::ptree tree;
    original.serialize(tree);
    MifarePlusSL3AccessInfo copy;
    copy.unSerialize(tree.get_child(original.getDefaultXmlNodeName()));
    EXPECT_TRUE(copy == original);
}

TEST(MifarePlusProbe, FindsTheSizeWithoutWriting)
{
    for (const int sectors : {32, 40})
    {
        Bench s(sectors);
        MifarePlusSL0Commands probe;
        probe.setReaderCardAdapter(s.commands->getReaderCardAdapter());
        EXPECT_TRUE(probe.probeLevel3());
        EXPECT_EQ(sectors == 40, probe.probeLevel3_4K());
        for (const ByteVector &command : s.transport->sent)
            EXPECT_EQ(0x70, command[0]);
    }
}

namespace
{
/// Runs the detection that takes place when a card is connected.
class DetectingReaderUnit : public PCSCReaderUnit
{
  public:
    DetectingReaderUnit()
        : PCSCReaderUnit("Test reader")
    {
    }

    std::string detect(const std::string &type)
    {
        return detect_mifareplus_security_level(createChip(type))->getCardType();
    }
};
}

TEST(MifarePlusDetection, FindsLevel3AndNeverWrites)
{
    for (const int sectors : {32, 40, 0})
    {
        auto card      = std::make_shared<FakeSL3Card>(sectors == 0 ? 32 : sectors);
        auto transport = std::make_shared<FakeDataTransport>(
            [card, sectors](const ByteVector &command) {
                // 0: a card in another level, which accepts everything but SL3 commands.
                if (sectors == 0)
                    return ByteVector{
                        static_cast<uint8_t>(command[0] == 0x70 ? 0x0B : 0x90)};
                return (*card)(command);
            });
        auto reader = std::make_shared<DetectingReaderUnit>();
        reader->setDataTransport(transport);

        const std::string expected = sectors == 0    ? "MifarePlusX"
                                     : sectors == 40 ? "MifarePlus_SL3_4K"
                                                     : "MifarePlus_SL3_2K";
        EXPECT_EQ(expected, reader->detect("MifarePlusX"));
        EXPECT_FALSE(transport->sent.empty());
        for (const ByteVector &command : transport->sent)
            EXPECT_EQ(0x70, command[0]);
    }
}

TEST(MifarePlusSL0, WritesValidTrailersOnly)
{
    int writes  = 0;
    auto adapter = std::make_shared<ReaderCardAdapter>();
    adapter->setDataTransport(
        std::make_shared<FakeDataTransport>([&writes](const ByteVector &command) {
            EXPECT_EQ(0xA8, command[0]);
            ++writes;
            return ByteVector{0x90};
        }));
    MifarePlusSL0Commands commands;
    commands.setReaderCardAdapter(adapter);

    EXPECT_TRUE(commands.writePerso(0x00, 0x03, {0, 0, 0, 0, 0, 0x0F, 0xFF, 0x07, 0x80,
                                                 0x69, 0, 0, 0, 0, 0, 0}));
    EXPECT_EQ(1, writes);
    EXPECT_FALSE(commands.writePerso(0x00, 0x03, {{0}}));
    EXPECT_EQ(1, writes);
}

TEST(MifarePlusResultChecker, OnlyAcceptsSuccess)
{
    MifarePlusISO7816ResultChecker checker;
    const ByteVector ok = {0x90, 0x01}, unknown = {0x55}, reader = {0x6A, 0x81};
    EXPECT_NO_THROW(checker.CheckResult(ok.data(), ok.size()));
    EXPECT_THROW(checker.CheckResult(unknown.data(), unknown.size()), CardException);
    EXPECT_THROW(checker.CheckResult(reader.data(), reader.size()), CardException);
}

TEST(MifarePlusSL1, FourKTreeHasEverySectorOnce)
{
    auto chip = std::make_shared<MifarePlusSL1_4kChip>();
    chip->setCommands(std::make_shared<MifarePlusSL1Commands>());
    EXPECT_EQ(40u, chip->getRootLocationNode()->getChildrens().size());
}

namespace
{
/// A reader specific implementation: it wraps the authentication, as the ones of Omnikey
/// and ACS do.
class RecordingSL1Commands : public MifarePlusSL1Commands
{
  public:
    bool AESAuthenticate(std::shared_ptr<AES128Key>, uint16_t keyslot) override
    {
        lastKeySlot() = keyslot;
        return true;
    }

    static uint16_t &lastKeySlot()
    {
        static uint16_t slot = 0;
        return slot;
    }
};
}

TEST(MifarePlusSL1, PolicyUsesTheReaderSpecificAuthentication)
{
    MifarePlusSL1Policy<RecordingSL1Commands, MifarePlusSL1Commands> commands;
    EXPECT_TRUE(commands.AESAuthenticateSL1(defaultKey()));
    EXPECT_EQ(0x9004, RecordingSL1Commands::lastKeySlot());
    EXPECT_TRUE(commands.switchLevel2(defaultKey()));
    EXPECT_EQ(0x9002, RecordingSL1Commands::lastKeySlot());
    EXPECT_TRUE(commands.switchLevel3(defaultKey()));
    EXPECT_EQ(0x9003, RecordingSL1Commands::lastKeySlot());
}

namespace
{
/// Connects a card in security level 1 to a reader of this type.
class Level1Reader : public PCSCReaderUnit
{
  public:
    explicit Level1Reader(PCSCReaderUnitType type = PCSC_RUT_DEFAULT)
        : PCSCReaderUnit("Test reader")
        , type_(type)
    {
    }

    PCSCReaderUnitType getPCSCType() const override
    {
        return type_;
    }

    /// An empty ATS answer means that the reader refuses to give it.
    std::shared_ptr<Chip> connect(const std::string &type, ByteVector ats)
    {
        transport = std::make_shared<FakeDataTransport>([ats](const ByteVector &command) {
            if (command == ByteVector{0xFF, 0xCA, 0x01, 0x00, 0x00})
            {
                ByteVector answer = ats;
                const ByteVector status =
                    ats.empty() ? ByteVector{0x6A, 0x81} : ByteVector{0x90, 0x00};
                answer.insert(answer.end(), status.begin(), status.end());
                return answer;
            }
            if (command == ByteVector{0xFF, 0xCA, 0x00, 0x00, 0x00})
                return ByteVector{1, 2, 3, 4, 0x90, 0x00};
            return ByteVector{0x6A, 0x81};
        });
        setDataTransport(transport);
        return adjustChip(createChip(type));
    }

    void force(const std::string &type)
    {
        d_card_type = type;
    }

    std::shared_ptr<FakeDataTransport> transport;

  private:
    PCSCReaderUnitType type_;
};

const ByteVector plusXAts        = {0x0C, 0x75, 0x77, 0x80, 0x02, 0xC1,
                                    0x05, 0x2F, 0x2F, 0x01, 0xBC, 0xD6};
const ByteVector plusSHistorical = {0xC1, 0x05, 0x2F, 0x2F, 0x00, 0x35, 0xC7};
}

TEST(MifarePlusDetection, FindsLevel1FromTheAts)
{
    const auto reader = std::make_shared<Level1Reader>();
    for (const ByteVector &ats : {plusXAts, plusSHistorical})
    {
        const auto chip = reader->connect("Mifare4K", ats);
        EXPECT_EQ("MifarePlus_SL1_4K", chip->getCardType());
        EXPECT_EQ("Mifare", chip->getGenericCardType());
        EXPECT_EQ((ByteVector{1, 2, 3, 4}), chip->getChipIdentifier());
        EXPECT_EQ("MifarePlus_SL1_2K", reader->connect("Mifare1K", ats)->getCardType());
    }

    // Only the ATS and the identifier are read.
    for (const ByteVector &command : reader->transport->sent)
    {
        EXPECT_EQ(0xFF, command[0]);
        EXPECT_EQ(0xCA, command[1]);
    }
}

TEST(MifarePlusDetection, KeepsTheOtherCards)
{
    const auto reader = std::make_shared<Level1Reader>();
    // No ATS, the one of a SmartMX, a truncated signature.
    for (const ByteVector &ats :
         {ByteVector{}, ByteVector{0x05, 0x78, 0x77, 0x80, 0x02}, ByteVector{0xC1, 0x05, 0x2F}})
    {
        EXPECT_EQ("Mifare4K", reader->connect("Mifare4K", ats)->getCardType());
        EXPECT_EQ("Mifare1K", reader->connect("Mifare1K", ats)->getCardType());
    }
    EXPECT_EQ("MifareMini", reader->connect("MifareMini", plusXAts)->getCardType());

    // The type asked by the application isn't changed.
    reader->force("Mifare4K");
    EXPECT_EQ("Mifare4K", reader->connect("Mifare4K", plusXAts)->getCardType());
}

/// A Mifare Plus in security level 1 must be read with the same commands as a Mifare
/// Classic, on every reader->
TEST(MifarePlusSL1, SendsTheMifareClassicCommandsOfTheReader)
{
    for (const auto type :
         {PCSC_RUT_DEFAULT, PCSC_RUT_SCM, PCSC_RUT_CHERRY, PCSC_RUT_SPRINGCARD,
          PCSC_RUT_OMNIKEY_XX27, PCSC_RUT_OMNIKEY_XX21, PCSC_RUT_ACS_ACR,
          PCSC_RUT_ACS_ACR_1222L, PCSC_RUT_ID3_CL1356})
    {
        SCOPED_TRACE(static_cast<int>(type));
        std::vector<std::vector<ByteVector>> sent;
        for (const std::string card : {"Mifare4K", "MifarePlus_SL1_4K"})
        {
            const auto reader = std::make_shared<Level1Reader>(type);
            const auto transport = std::make_shared<FakeDataTransport>(
                [](const ByteVector &) { return ByteVector{0x90, 0x00}; });
            reader->setDataTransport(transport);
            const auto commands = std::dynamic_pointer_cast<MifareCommands>(
                reader->createChip(card)->getCommands());
            ASSERT_TRUE(commands);

            const auto key = std::make_shared<MifareKey>("ff ff ff ff ff ff");
            const auto run = [](const std::function<void()> &call) {
                try
                {
                    call();
                }
                catch (const std::exception &)
                {
                    // The empty answers don't matter, only what is sent does.
                }
            };
            run([&] { commands->loadKey(0, KT_KEY_A, key, true); });
            run([&] { commands->authenticate(4, 0, KT_KEY_A); });
            run([&] { commands->readBinary(4, 16); });
            run([&] { commands->updateBinary(4, ByteVector(16, 1)); });
            run([&] { commands->increment(4, 1); });
            run([&] { commands->decrement(4, 1); });
            run([&] { commands->copyValueBlock(4, 5); });
            sent.push_back(transport->sent);
        }
        EXPECT_FALSE(sent[0].empty());
        EXPECT_EQ(sent[0], sent[1]);
    }
}

TEST(MifarePlusSL1, HasTheServicesOfAMifareClassic)
{
    const auto chip = std::make_shared<MifarePlusSL1_4kChip>();
    EXPECT_TRUE(chip->getService(CST_NFC_TAG));
    EXPECT_TRUE(chip->getService(CST_ACCESS_CONTROL));
    EXPECT_TRUE(std::dynamic_pointer_cast<MifarePlusSL1StorageCardService>(
        chip->getService(CST_STORAGE)));
}

TEST(MifareSectorAccessBits, FromArrayIsTheInverseOfToArray)
{
    MifareAccessInfo::SectorAccessBits bits;
    bits.setAReadBWriteConfiguration();
    MifareAccessInfo::SectorAccessBits copy;
    EXPECT_TRUE(copy.fromArray(bits.toArray()));
    EXPECT_EQ(bits.toArray(), copy.toArray());
    EXPECT_FALSE(copy.fromArray({0x00, 0x00, 0x00}));
    EXPECT_EQ(bits.toArray(), copy.toArray());
}

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <memory>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/felica/felicachip.hpp>
#include <logicalaccess/plugins/cards/felica/felicaliteaccessinfo.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>
#include <logicalaccess/plugins/cards/felica/felicalocation.hpp>
#include <logicalaccess/plugins/cards/felica/nfctag3cardservice.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>
#include <logicalaccess/plugins/readers/pcsc/atrparser.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicaacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicascmcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicaspringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/springcardreaderunit.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{
struct ScmReader
{
    ScmReader()
    {
        transport = std::make_shared<FakeDataTransport>([this](const ByteVector &) {
            ByteVector answer(8, 0x01); // IDm
            if (!body.empty())
            {
                answer.insert(answer.end(), body.begin(), body.end());
                answer.push_back(0x90);
                answer.push_back(0x00);
                return answer;
            }
            answer.push_back(statusFlag1);
            answer.push_back(statusFlag1 == 0 ? 0x00 : 0xA8);
            answer.push_back(0x90);
            answer.push_back(0x00);
            return answer;
        });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        scm.setReaderCardAdapter(adapter);
    }

    unsigned char statusFlag1 = 0x00;
    /// Replaces the status flags, for the commands other than write.
    ByteVector body;
    std::shared_ptr<FakeDataTransport> transport;
    FeliCaSCMCommands scm;
    FeliCaCommands &commands = scm;
};
}

TEST(FeliCaSCM, OtherCommandsHaveALengthByte)
{
    ScmReader reader;
    const std::vector<ByteVector> &sent = reader.transport->sent;

    reader.body = {0x00, 0x00, 0x01};
    reader.body.insert(reader.body.end(), 16, 0xCD);
    EXPECT_EQ(ByteVector(16, 0xCD), reader.commands.read(0x000B, 0x8001));
    EXPECT_EQ((ByteVector{0xFF, 0x46, 0x01, 0x01, 0x04, 0x00, 0x0B, 0x80, 0x01}),
              sent.back());

    reader.body = {0x01, 0x12, 0x34};
    EXPECT_EQ(std::vector<unsigned short>{0x1234},
              reader.commands.requestServices(std::vector<unsigned short>{0x000B}));
    EXPECT_EQ((ByteVector{0xFF, 0x42, 0x01, 0x00, 0x02, 0x00, 0x0B}), sent.back());

    EXPECT_EQ(std::vector<unsigned short>{0x1234}, reader.commands.getSystemCodes());
    EXPECT_EQ((ByteVector{0xFF, 0x4A, 0x00, 0x00, 0x00}), sent.back());

    EXPECT_EQ(0x01, reader.commands.requestResponse());
    EXPECT_EQ((ByteVector{0xFF, 0x44, 0x00, 0x00, 0x00}), sent.back());
}

TEST(FeliCaSCM, WriteSendsServicesBlocksAndData)
{
    ScmReader reader;
    reader.commands.write(0x0009, std::vector<unsigned short>{0x8001, 0x8002},
                          ByteVector(32, 0xAB));

    // uTrust 4701F manual, FeliCa write: FF 48 services blocks 2*(P1 + P2) + 16*P2
    ByteVector expected = {0xFF, 0x48, 0x01, 0x02, 38, 0x00, 0x09, 0x80, 0x01, 0x80, 0x02};
    expected.insert(expected.end(), 32, 0xAB);
    ASSERT_EQ(1u, reader.transport->sent.size());
    EXPECT_EQ(expected, reader.transport->sent[0]);
}

TEST(FeliCaSCM, WriteCompletesTheLastBlock)
{
    ScmReader reader;
    reader.commands.write(0x0009, 0x8001, ByteVector(5, 0xAB));
    ASSERT_EQ(1u, reader.transport->sent.size());
    const ByteVector &sent = reader.transport->sent[0];
    ASSERT_EQ(5u + 4u + 16u, sent.size());
    EXPECT_EQ(0xAB, sent[13]);
    EXPECT_EQ(0x00, sent[14]);
}

TEST(FeliCaSCM, WriteRefusesDataThatDoesNotMatchTheBlocks)
{
    ScmReader reader;
    EXPECT_THROW(reader.commands.write(0x0009, 0x8001, ByteVector(17, 0xAB)),
                 std::invalid_argument);
    // A block without data would be cleared.
    EXPECT_THROW(reader.commands.write(0x0009,
                                       std::vector<unsigned short>{0x8001, 0x8002},
                                       ByteVector(16, 0xAB)),
                 std::invalid_argument);
    EXPECT_TRUE(reader.transport->sent.empty());
}

TEST(FeliCaSCM, WriteReportsTheErrorOfTheCard)
{
    ScmReader reader;
    reader.statusFlag1 = 0xFF;
    EXPECT_THROW(reader.commands.write(0x0009, 0x8001, ByteVector(16, 0xAB)),
                 CardException);
}

namespace
{
/// An NFC Forum Type 3 tag in memory.
class FakeType3Tag : public FeliCaCommands
{
  public:
    FakeType3Tag()
    {
        // Version 1.0, Nbr 4, Nbw 1, Nmaxb 13, read/write. Digital Protocol, T3T.
        memory[0] = {0x10, 0x04, 0x01, 0x00, 0x0D, 0, 0, 0, 0, 0x00, 0x01, 0, 0, 0, 0, 0};
        updateChecksum();
    }

    void updateChecksum()
    {
        unsigned int sum = 0;
        for (int i = 0; i < 14; ++i)
            sum += memory[0][i];
        memory[0][14] = static_cast<unsigned char>(sum >> 8);
        memory[0][15] = static_cast<unsigned char>(sum & 0xff);
    }

    std::vector<unsigned short> getSystemCodes() override { return {0x12FC}; }
    std::vector<unsigned short>
    requestServices(const std::vector<unsigned short> &codes) override
    {
        return codes;
    }
    unsigned char requestResponse() override { return 0; }

    ByteVector read(const std::vector<unsigned short> &,
                    const std::vector<unsigned short> &blocks) override
    {
        ByteVector data;
        for (const auto block : blocks)
        {
            memory[block].resize(16);
            data.insert(data.end(), memory[block].begin(), memory[block].end());
        }
        return data;
    }

    void write(const std::vector<unsigned short> &,
               const std::vector<unsigned short> &blocks, const ByteVector &data) override
    {
        if (blocks.size() != 1) // Nbw, and the limit of a FeliCa Lite
            throw CardException("Too many blocks");
        if (failOnBlock == blocks[0])
            throw CardException("Card removed");
        writes.push_back(blocks[0]);
        writeFlags.push_back(memory[0][9]);
        memory[blocks[0]] = data;
        memory[blocks[0]].resize(16);
    }

    std::map<unsigned short, ByteVector> memory;
    std::vector<unsigned short> writes;
    /// WriteFlag at the time of each write.
    std::vector<unsigned char> writeFlags;
    int failOnBlock = -1;
};

struct Type3Bench
{
    Type3Bench()
        : tag(std::make_shared<FakeType3Tag>())
        , chip(std::make_shared<FeliCaChip>())
    {
        tag->setChip(chip);
        chip->setCommands(tag);
        service =
            std::dynamic_pointer_cast<NFCTag3CardService>(chip->getService(CST_NFC_TAG));
    }

    static std::shared_ptr<NdefMessage> text(size_t length)
    {
        auto message = std::make_shared<NdefMessage>();
        message->addTextRecord(std::string(length, 'a'), "en");
        return message;
    }

    std::shared_ptr<FakeType3Tag> tag;
    std::shared_ptr<FeliCaChip> chip;
    std::shared_ptr<NFCTag3CardService> service;
};
}

TEST(NfcTag3, WriteThenRead)
{
    Type3Bench b;
    const auto message = Type3Bench::text(20);
    b.service->writeNDEF(message);

    // The message is only valid once it is complete.
    EXPECT_EQ((std::vector<unsigned short>{0, 1, 2, 0}), b.tag->writes);
    EXPECT_EQ((std::vector<unsigned char>{0x00, 0x0F, 0x0F, 0x0F}), b.tag->writeFlags);
    EXPECT_EQ(0x00, b.tag->memory[0][9]);

    const auto read = b.service->readNDEF();
    ASSERT_TRUE(read);
    EXPECT_EQ(message->encode(), read->encode());

    b.service->eraseNDEF();
    EXPECT_FALSE(b.service->readNDEF());
}

TEST(NfcTag3, InterruptedWriteIsNoticed)
{
    Type3Bench b;
    b.service->writeNDEF(Type3Bench::text(20));
    b.tag->failOnBlock = 2;
    EXPECT_THROW(b.service->writeNDEF(Type3Bench::text(25)), CardException);
    EXPECT_THROW(b.service->readNDEF(), CardException);

    b.tag->failOnBlock = -1;
    b.service->writeNDEF(Type3Bench::text(5));
    EXPECT_TRUE(b.service->readNDEF());
}

TEST(NfcTag3, NothingIsWrittenWhenTheTagCannotTakeTheMessage)
{
    Type3Bench b;
    EXPECT_THROW(b.service->writeNDEF(Type3Bench::text(13 * 16)), CardException);

    b.tag->memory[0][10] = 0x00; // read only
    b.tag->updateChecksum();
    EXPECT_THROW(b.service->writeNDEF(Type3Bench::text(5)), CardException);

    b.tag->memory[0].assign(16, 0x00); // not formatted
    EXPECT_THROW(b.service->writeNDEF(Type3Bench::text(5)), CardException);

    EXPECT_TRUE(b.tag->writes.empty());
}

TEST(FeliCaStorage, EraseWritesOneBlockAtATime)
{
    Type3Bench b;
    auto location   = std::make_shared<FeliCaLocation>();
    location->code  = FELICA_CODE_NDEF_WRITE;
    location->block = 11;
    std::dynamic_pointer_cast<StorageCardService>(b.chip->getService(CST_STORAGE))
        ->erase(location, nullptr);
    EXPECT_EQ((std::vector<unsigned short>{11, 12, 13}), b.tag->writes);
}

namespace
{
const ByteVector IDM = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};

ByteVector concat(std::initializer_list<ByteVector> parts)
{
    ByteVector result;
    for (const ByteVector &part : parts)
        result.insert(result.end(), part.begin(), part.end());
    return result;
}

/// An ACS reader with a card that gives a fixed answer.
struct AcsReader
{
    AcsReader()
    {
        transport = std::make_shared<FakeDataTransport>([this](const ByteVector &apdu) {
            return apdu[1] == 0xCA ? concat({IDM, {0x90, 0x00}})
                                   : concat({answer, {0x90, 0x00}});
        });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        acs.setReaderCardAdapter(adapter);
    }

    /// Prepare the answer of the card.
    void cardAnswers(unsigned char code, const ByteVector &body)
    {
        answer = concat({{0xD5, 0x41, 0x00, static_cast<unsigned char>(10 + body.size()),
                          code},
                         IDM,
                         body});
    }

    ByteVector answer;
    std::shared_ptr<FakeDataTransport> transport;
    FeliCaACSACRCommands acs;
    FeliCaCommands &commands = acs;
};
}

TEST(FeliCaACS, Read)
{
    // ACR122U API 2.02, section 7.3.
    AcsReader reader;
    const ByteVector block(16, 0xAA);
    reader.cardAnswers(0x07, concat({{0x00, 0x00, 0x01}, block}));
    EXPECT_EQ(block, reader.commands.read(0x0109, 0));
    EXPECT_EQ(concat({{0xFF, 0x00, 0x00, 0x00, 0x13, 0xD4, 0x40, 0x01, 0x10, 0x06},
                      IDM,
                      {0x01, 0x09, 0x01, 0x01, 0x80, 0x00}}),
              reader.transport->sent.back());

    // Block numbers above 255 use two bytes, low byte first.
    reader.commands.read(0x000B, 0x0102);
    EXPECT_EQ(concat({{0xFF, 0x00, 0x00, 0x00, 0x14, 0xD4, 0x40, 0x01, 0x11, 0x06},
                      IDM,
                      {0x01, 0x0B, 0x00, 0x01, 0x00, 0x02, 0x01}}),
              reader.transport->sent.back());
}

TEST(FeliCaACS, Write)
{
    AcsReader reader;
    reader.cardAnswers(0x09, {0x00, 0x00});
    reader.commands.write(0x0009, 1, ByteVector(5, 0xAB));
    EXPECT_EQ(concat({{0xFF, 0x00, 0x00, 0x00, 0x23, 0xD4, 0x40, 0x01, 0x20, 0x08},
                      IDM,
                      {0x01, 0x09, 0x00, 0x01, 0x80, 0x01},
                      ByteVector(5, 0xAB),
                      ByteVector(11, 0x00)}),
              reader.transport->sent.back());
}

TEST(FeliCaACS, OtherCommands)
{
    AcsReader reader;
    reader.cardAnswers(0x0D, {0x02, 0x12, 0xFC, 0x00, 0x03});
    EXPECT_EQ((std::vector<unsigned short>{0x12FC, 0x0003}),
              reader.commands.getSystemCodes());
    reader.cardAnswers(0x03, {0x01, 0x34, 0x12});
    EXPECT_EQ(0x1234, reader.commands.requestService(0x000B));
    reader.cardAnswers(0x05, {0x02});
    EXPECT_EQ(0x02, reader.commands.requestResponse());
}

TEST(FeliCaACS, Errors)
{
    AcsReader reader;
    // Refused by the card
    reader.cardAnswers(0x07, {0x01, 0xA8});
    EXPECT_THROW(reader.commands.read(0x000B, 0), CardException);
    reader.cardAnswers(0x09, {0xFF, 0x70});
    EXPECT_THROW(reader.commands.write(0x0009, 0, ByteVector(16)), CardException);
    // No answer from the card
    reader.answer = {0xD5, 0x41, 0x01};
    EXPECT_THROW(reader.commands.read(0x000B, 0), CardException);
    // Truncated answer
    reader.cardAnswers(0x07, {0x00, 0x00, 0x01, 0xAA});
    EXPECT_THROW(reader.commands.read(0x000B, 0), CardException);
}

TEST(FeliCaACS, CardIsRecognized)
{
    EXPECT_EQ("FeliCa",
              ATRParser::guessCardType("3B8F8001804F0CA00000030603F011000000008A"));
    EXPECT_EQ("FeliCa",
              ATRParser::guessCardType("3B8F8001804F0CA00000030603F0120000000089"));
}

namespace
{
/// A SpringCard reader with a card that gives a fixed answer to native commands.
struct SpringCardReader
{
    SpringCardReader()
    {
        transport = std::make_shared<FakeDataTransport>([this](const ByteVector &apdu) {
            switch (apdu[1])
            {
            case 0xCA: return concat({IDM, {0x90, 0x00}});
            case 0xB0: return concat({ByteVector(16, apdu[3]), {0x90, 0x00}});
            case 0xFE: return concat({answer, {0x90, 0x00}});
            default: return ByteVector{0x90, 0x00};
            }
        });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        springcard.setReaderCardAdapter(adapter);
    }

    /// Prepare the answer of the card.
    void cardAnswers(unsigned char code, const ByteVector &body)
    {
        answer = concat(
            {{static_cast<unsigned char>(10 + body.size()), code}, IDM, body});
    }

    ByteVector answer;
    std::shared_ptr<FakeDataTransport> transport;
    FeliCaSpringCardCommands springcard;
    FeliCaCommands &commands = springcard;
};
}

TEST(FeliCaSpringCard, Read)
{
    // H663 developer's manual (PMD2271), sections 3.3.6 and 4.6.1.
    SpringCardReader reader;
    EXPECT_EQ(concat({ByteVector(16, 0x01), ByteVector(16, 0x02)}),
              reader.commands.read(0x000B, std::vector<unsigned short>{1, 0x0102}));
    EXPECT_EQ((std::vector<ByteVector>{{0xFF, 0xFB, 0xFC, 0x01, 0x02, 0x00, 0x0B},
                                       {0xFF, 0xB0, 0x00, 0x01, 0x10},
                                       {0xFF, 0xB0, 0x01, 0x02, 0x10}}),
              reader.transport->sent);
}

TEST(FeliCaSpringCard, WriteSendsWholeBlocks)
{
    SpringCardReader reader;
    reader.commands.write(0x0009, std::vector<unsigned short>{1, 0x0102},
                          ByteVector(21, 0xAB));
    EXPECT_EQ((std::vector<ByteVector>{
                  {0xFF, 0xFB, 0xFC, 0x02, 0x02, 0x00, 0x09},
                  concat({{0xFF, 0xD6, 0x00, 0x01, 0x10}, ByteVector(16, 0xAB)}),
                  concat({{0xFF, 0xD6, 0x01, 0x02, 0x10},
                          ByteVector(5, 0xAB),
                          ByteVector(11, 0x00)})}),
              reader.transport->sent);

    reader.transport->sent.clear();
    EXPECT_THROW(reader.commands.write(0x0009, 1, ByteVector(17, 0xAB)),
                 std::invalid_argument);
    EXPECT_TRUE(reader.transport->sent.empty());
}

TEST(FeliCaSpringCard, NativeCommands)
{
    SpringCardReader reader;
    reader.cardAnswers(0x0D, {0x02, 0x12, 0xFC, 0x00, 0x03});
    EXPECT_EQ((std::vector<unsigned short>{0x12FC, 0x0003}),
              reader.commands.getSystemCodes());
    // ENCAPSULATE, JIS X 6319-4 protocol: the reader adds the CRC.
    EXPECT_EQ(concat({{0xFF, 0xFE, 0x07, 0x08, 0x0A, 0x0A, 0x0C}, IDM}),
              reader.transport->sent.back());

    reader.cardAnswers(0x03, {0x01, 0x34, 0x12});
    EXPECT_EQ(std::vector<unsigned short>{0x1234},
              reader.commands.requestServices(std::vector<unsigned short>{0x000B}));
    EXPECT_EQ(concat({{0xFF, 0xFE, 0x07, 0x08, 0x0D, 0x0D, 0x02}, IDM, {0x01, 0x0B, 0x00}}),
              reader.transport->sent.back());

    reader.cardAnswers(0x05, {0x02});
    EXPECT_EQ(0x02, reader.commands.requestResponse());

    reader.answer = {};
    EXPECT_THROW(reader.commands.requestResponse(), CardException);
}

TEST(FeliCaSpringCard, BlocksOfOneCommand)
{
    // The MAC of a FeliCa Lite covers the blocks read by the same command.
    SpringCardReader reader;
    reader.cardAnswers(0x07, concat({{0x00, 0x00, 0x02}, ByteVector(32, 0xAB)}));
    EXPECT_EQ(ByteVector(32, 0xAB), reader.commands.readAtOnce(0x000B, {0x05, 0x91}));
    // FeliCa Lite-S User's Manual, figure 4-5
    EXPECT_EQ(concat({{0xFF, 0xFE, 0x07, 0x08, 0x12, 0x12, 0x06},
                      IDM,
                      {0x01, 0x0B, 0x00, 0x02, 0x80, 0x05, 0x80, 0x91}}),
              reader.transport->sent.back());

    // Warning of a worn card: the data is written.
    reader.cardAnswers(0x09, {0xFF, 0x71});
    reader.commands.writeAtOnce(0x0009, {0x05, 0x91}, ByteVector(32, 0xAB));
    reader.cardAnswers(0x09, {0xFF, 0x70});
    EXPECT_THROW(reader.commands.writeAtOnce(0x0009, {0x05, 0x91}, ByteVector(32, 0xAB)),
                 CardException);
}

namespace
{
/// A FeliCa Lite or Lite-S in memory, as the user's manual describes them.
class FakeLite : public FeliCaCommands
{
  public:
    explicit FakeLite(bool isLiteS)
        : liteS(isLiteS)
    {
        for (int i = 0; i < 15; ++i)
            blocks[i] = ByteVector(16, 0x00);
        blocks[0x82] = concat({IDM, ByteVector(8, 0x00)});
        blocks[0x83] =
            concat({IDM, {0x00, static_cast<unsigned char>(liteS ? 0xF1 : 0xF0)},
                    ByteVector(6, 0xFF)});
        blocks[0x86] = ByteVector(16, 0x00);
        blocks[0x87] = ByteVector(16, 0x5A);
        blocks[0x88] = concat({{0xFF, 0xFF, 0xFF, 0x00, 0xFF}, ByteVector(11, 0x00)});
        if (liteS)
        {
            blocks[0x90] = concat({{0x00, 0xFE, 0xFF}, ByteVector(13, 0x00)});
            blocks[0x92] = ByteVector(16, 0x00);
        }
        powerOff();
    }

    /// The configuration applies when the card leaves the reader.
    void powerOff()
    {
        if (config.size() && config[2] == 0xFF && blocks[0x88][2] == 0x00 && liteS)
            std::fill_n(blocks[0x90].begin(), 3, static_cast<unsigned char>(0));
        config = blocks[0x88];
        challenge.clear();
        if (liteS)
            blocks[0x92] = ByteVector(16, 0x00);
    }

    std::vector<unsigned short> getSystemCodes() override { return {}; }
    std::vector<unsigned short>
    requestServices(const std::vector<unsigned short> &) override
    {
        return {};
    }
    unsigned char requestResponse() override { return 0; }

    ByteVector read(const std::vector<unsigned short> &codes,
                    const std::vector<unsigned short> &list) override
    {
        // The read/write service can also read the blocks that aren't read-only.
        EXPECT_TRUE(codes == std::vector<unsigned short>{0x000B} ||
                    codes == std::vector<unsigned short>{0x0009});
        EXPECT_LE(list.size(), 4u);
        const unsigned short macBlock = liteS ? 0x91 : 0x81;
        ByteVector data, numbers;
        for (const auto block : list)
        {
            numbers.push_back(static_cast<unsigned char>(block));
            numbers.push_back(0x00);
            if (block == macBlock)
                continue;
            if (!blocks.count(block))
                throw CardException("Unknown block");
            if (block < 15 && bit(6, block) && blocks[0x92][0] != 1)
                throw CardException("Authentication needed");
            data = concat({data, block == 0x87 ? ByteVector(16, 0x00) : blocks[block]});
        }
        if (list.back() == macBlock)
        {
            if (challenge.empty())
                throw CardException("No challenge");
            numbers.resize(8, 0xFF);
            ByteVector mac =
                computeMac(false, liteS ? concat({numbers, data}) : data);
            if (wrongMac)
                mac[0] ^= 1;
            data = concat({data, mac, ByteVector(8, 0x00)});
        }
        if (changeData)
            data[0] ^= 1;
        return data;
    }

    void write(const std::vector<unsigned short> &codes,
               const std::vector<unsigned short> &list, const ByteVector &data) override
    {
        EXPECT_EQ(std::vector<unsigned short>{0x0009}, codes);
        ASSERT_EQ(16 * list.size(), data.size());
        const auto block   = list[0];
        const bool withMac = list.size() == 2;
        ByteVector value(data.begin(), data.begin() + 16);
        if (block == 0x80)
        {
            challenge = value;
            return;
        }
        if (withMac)
        {
            const ByteVector counter(blocks[0x90].begin(), blocks[0x90].begin() + 3);
            const ByteVector expected = computeMac(
                true, concat({counter,
                              {0x00, static_cast<unsigned char>(block), 0x00, 0x91, 0x00},
                              value}));
            if (!liteS || list[1] != 0x91 || challenge.empty() ||
                ByteVector(data.begin() + 16, data.end()) !=
                    concat({expected, counter, ByteVector(5, 0x00)}))
                throw CardException("Wrong MAC");
        }
        checkWritable(block, withMac);
        if (block == 0x88)
        {
            if (config[2] != 0xFF)
                std::copy_n(config.begin() + 2, 4, value.begin() + 2);
            for (int i = 0; i < 2; ++i)
                value[i] &= config[i];
            for (int i = 6; i < 13; ++i)
                value[i] |= config[i];
        }
        blocks[block] = value;
        if (liteS && (block != 0x92 || config[12] == 1))
        {
            for (int i = 0; i < 3 && ++blocks[0x90][i] == 0; ++i)
                ;
        }
        writes.push_back(withMac ? block + 0x100 : block);
    }

    std::map<unsigned short, ByteVector> blocks;
    /// The written blocks, + 100h with a MAC
    std::vector<int> writes;
    ByteVector challenge;
    bool liteS;
    bool wrongMac   = false;
    bool changeData = false;

  private:
    bool bit(int index, unsigned short block) const
    {
        return liteS && (((config[index] | (config[index + 1] << 8)) >> block) & 1);
    }

    void checkWritable(unsigned short block, bool withMac) const
    {
        const int writable = config[0] | (config[1] << 8);
        bool allowed       = false;
        if (block < 15)
            allowed = ((writable >> block) & 1) && (!bit(10, block) || withMac) &&
                      (!bit(8, block) || blocks.at(0x92)[0] == 1);
        else if (block == 0x86 || block == 0x87)
            allowed = config[2] == 0xFF || (liteS && config[5] == 1 && withMac);
        else if (block == 0x88)
            allowed = config[2] == 0xFF || (writable & 0x8000);
        else if (block == 0x92)
            allowed = liteS && (config[12] == 0 || withMac);
        if (!allowed)
            throw CardException("Write refused");
    }

    ByteVector computeMac(bool write, const ByteVector &data) const
    {
        ByteVector key =
            FeliCaLiteCommands::computeSessionKey(blocks.at(0x87), challenge);
        if (write)
            std::rotate(key.begin(), key.begin() + 8, key.end());
        return FeliCaLiteCommands::computeMac(key, challenge, data);
    }

    ByteVector config;
};

struct LiteBench
{
    explicit LiteBench(bool isLiteS)
        : card(std::make_shared<FakeLite>(isLiteS))
    {
        if (isLiteS)
            chip = std::make_shared<FeliCaLiteSChip>();
        else
            chip = std::make_shared<FeliCaLiteChip>();
        card->setChip(chip);
        chip->setCommands(card);
        lite    = chip->getFeliCaLiteCommands();
        storage = std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    }

    static std::shared_ptr<TripleDESKey> key(unsigned char value)
    {
        return std::make_shared<TripleDESKey>(ByteVector(16, value));
    }

    static std::shared_ptr<AccessInfo> access(unsigned char value)
    {
        auto ai = std::make_shared<FeliCaLiteAccessInfo>();
        ai->key = key(value);
        return ai;
    }

    static std::shared_ptr<FeliCaLocation> at(unsigned short block)
    {
        auto location   = std::make_shared<FeliCaLocation>();
        location->code  = FELICA_CODE_NDEF_WRITE;
        location->block = block;
        return location;
    }

    std::shared_ptr<FakeLite> card;
    std::shared_ptr<FeliCaLiteChip> chip;
    std::shared_ptr<FeliCaLiteCommands> lite;
    std::shared_ptr<StorageCardService> storage;
};

const ByteVector DATA = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17};
}

TEST(FeliCaLite, MacOfTheManual)
{
    // FeliCa Lite-S User's Manual 1.4, table 6-12: the MAC_A of 1, 2 and 3 times the ID.
    const ByteVector challenge = {0xF1, 0x87, 0x5A, 0x01, 0xF9, 0xB2, 0x9E, 0x4C,
                                  0x06, 0xA1, 0xCE, 0xC4, 0x16, 0x55, 0x85, 0xCF};
    const ByteVector id        = {0x29, 0x9F, 0xFA, 0x53, 0xAB, 0x75, 0x87, 0x6E,
                                  0x57, 0x4E, 0x10, 0x2A, 0x94, 0x16, 0xBC, 0x8E};
    const auto key = FeliCaLiteCommands::computeSessionKey(ByteVector(16, 0xFF), challenge);

    EXPECT_EQ((ByteVector{0xEE, 0xF4, 0xB0, 0xBB, 0x5E, 0x3B, 0x6C, 0x8B}),
              FeliCaLiteCommands::computeMac(
                  key, challenge,
                  concat({{0x82, 0x00, 0x91, 0x00, 0xFF, 0xFF, 0xFF, 0xFF}, id})));
    EXPECT_EQ((ByteVector{0x4E, 0xC7, 0xC5, 0x5A, 0x17, 0x29, 0xCA, 0xAE}),
              FeliCaLiteCommands::computeMac(
                  key, challenge,
                  concat({{0x82, 0x00, 0x82, 0x00, 0x91, 0x00, 0xFF, 0xFF}, id, id})));
    EXPECT_EQ((ByteVector{0xD9, 0x9A, 0xE9, 0x6E, 0x0C, 0x48, 0x2C, 0xE4}),
              FeliCaLiteCommands::computeMac(
                  key, challenge,
                  concat({{0x82, 0x00, 0x82, 0x00, 0x82, 0x00, 0x91, 0x00}, id, id, id})));
}

TEST(FeliCaLite, MacOfNfcpy)
{
    // Tests of nfcpy, key "0123456789abcdef": its halves are reversed on the card.
    const ByteVector cardKey   = {0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31, 0x30,
                                  0x66, 0x65, 0x64, 0x63, 0x62, 0x61, 0x39, 0x38};
    const ByteVector challenge = {7, 6, 5, 4, 3, 2, 1, 0, 15, 14, 13, 12, 11, 10, 9, 8};
    ByteVector key             = FeliCaLiteCommands::computeSessionKey(cardKey, challenge);
    // FeliCa Lite: MAC block of an empty ID
    EXPECT_EQ((ByteVector{0xCC, 0x97, 0xF1, 0xB9, 0x7B, 0x8B, 0xBC, 0x79}),
              FeliCaLiteCommands::computeMac(key, challenge, ByteVector(16, 0x00)));
    // FeliCa Lite-S: write of the STATE block
    std::rotate(key.begin(), key.begin() + 8, key.end());
    EXPECT_EQ((ByteVector{0x17, 0xC1, 0x9E, 0x3B, 0xBD, 0xC3, 0xE8, 0xBD}),
              FeliCaLiteCommands::computeMac(
                  key, challenge,
                  concat({{0x00, 0xFE, 0xFF, 0x00, 0x92, 0x00, 0x91, 0x00, 0x01},
                          ByteVector(15, 0x00)})));
}

TEST(FeliCaLite, AuthenticationAndReadWithMac)
{
    for (const bool isLiteS : {false, true})
    {
        LiteBench b(isLiteS);
        EXPECT_THROW(b.lite->readWithMac({0}), LibLogicalAccessException);
        EXPECT_THROW(b.lite->authenticateCard(LiteBench::key(0x11)), CardException);
        EXPECT_THROW(b.lite->readWithMac({0}), LibLogicalAccessException);

        b.lite->authenticateCard(LiteBench::key(0x5A));
        b.card->blocks[2] = ByteVector(16, 0x22);
        EXPECT_EQ(concat({ByteVector(16, 0x00), ByteVector(16, 0x22)}),
                  b.lite->readWithMac({1, 2}));
        EXPECT_THROW(b.lite->readWithMac({1, 2, 3, 4}), std::invalid_argument);

        b.card->changeData = true;
        EXPECT_THROW(b.lite->readWithMac({1}), CardException);
        b.card->changeData = false;
        EXPECT_THROW(b.lite->readWithMac({1}), LibLogicalAccessException);
        EXPECT_TRUE(b.card->writes.empty());
    }
}

TEST(FeliCaLite, ReaderAuthenticationAndWriteWithMac)
{
    LiteBench b(true);
    b.lite->authenticateCard(LiteBench::key(0x5A));
    b.lite->authenticateReader();
    EXPECT_EQ(0x01, b.card->blocks[0x92][0]);
    for (unsigned char i = 0; i < 3; ++i) // The write counter changes
    {
        b.lite->writeWithMac(5, ByteVector(16, i));
        EXPECT_EQ(ByteVector(16, i), b.card->blocks[5]);
    }

    LiteBench lite(false);
    lite.lite->authenticateCard(LiteBench::key(0x5A));
    EXPECT_THROW(lite.lite->authenticateReader(), LibLogicalAccessException);
    EXPECT_THROW(lite.lite->writeWithMac(5, ByteVector(16, 1)), LibLogicalAccessException);
}

TEST(FeliCaLite, StorageWithAKey)
{
    for (const bool isLiteS : {false, true})
    {
        LiteBench b(isLiteS);
        b.storage->writeData(LiteBench::at(3), LiteBench::access(0x5A), nullptr, DATA,
                             CB_AUTOSWITCHAREA);
        const int mac = isLiteS ? 0x100 : 0;
        EXPECT_EQ((std::vector<int>{3 + mac, 4 + mac}), b.card->writes);
        EXPECT_EQ(DATA, b.storage->readData(LiteBench::at(3), LiteBench::access(0x5A),
                                            DATA.size(), CB_AUTOSWITCHAREA));
        // More than one command
        EXPECT_EQ(70u, b.storage
                           ->readData(LiteBench::at(0), LiteBench::access(0x5A), 70,
                                      CB_AUTOSWITCHAREA)
                           .size());
        // Without key: as before
        EXPECT_EQ(DATA, b.storage->readData(LiteBench::at(3),
                                            std::make_shared<FeliCaLiteAccessInfo>(),
                                            DATA.size(), CB_AUTOSWITCHAREA));

        const auto writes = b.card->writes;
        EXPECT_THROW(b.storage->writeData(LiteBench::at(3), LiteBench::access(0x11), nullptr,
                                          DATA, CB_AUTOSWITCHAREA),
                     CardException);
        EXPECT_THROW(b.storage->writeData(LiteBench::at(14), LiteBench::access(0x5A),
                                          nullptr, DATA, CB_AUTOSWITCHAREA),
                     std::invalid_argument);
        EXPECT_THROW(b.storage->writeData(LiteBench::at(3), LiteBench::access(0x5A), nullptr,
                                          DATA, CB_DEFAULT),
                     std::invalid_argument);
        EXPECT_EQ(writes, b.card->writes);

        b.storage->erase(LiteBench::at(12), LiteBench::access(0x5A));
        EXPECT_EQ(12 + mac, b.card->writes[writes.size()]);
    }
}

TEST(FeliCaLite, ProtectedBlocks)
{
    LiteBench b(true);
    auto configuration = b.lite->readConfiguration();
    EXPECT_TRUE(configuration.systemWritable);
    EXPECT_EQ(0x7FFF, configuration.writableBlocks);
    configuration.readAuthentication  = 1 << 3;
    configuration.writeAuthentication = 1 << 3;
    configuration.writeMac            = 1 << 3;
    // Anybody could pass the authentication
    EXPECT_THROW(b.lite->writeConfiguration(configuration), std::invalid_argument);
    EXPECT_TRUE(b.card->writes.empty());
    configuration.authenticationWithMac = true;
    b.lite->writeConfiguration(configuration);
    // Table 3-2: byte 4 must be 07h.
    EXPECT_EQ((ByteVector{0xFF, 0xFF, 0xFF, 0x00, 0x07, 0x00, 0x08, 0x00, 0x08, 0x00, 0x08,
                          0x00, 0x01, 0x00, 0x00, 0x00}),
              b.card->blocks[0x88]);
    b.card->powerOff();

    const ByteVector data(16, 0x33);
    EXPECT_THROW(b.storage->writeData(LiteBench::at(3), nullptr, nullptr, data, CB_DEFAULT),
                 CardException);
    b.storage->writeData(LiteBench::at(3), LiteBench::access(0x5A), nullptr, data,
                         CB_DEFAULT);
    b.card->powerOff();
    EXPECT_THROW(b.storage->readData(LiteBench::at(3), nullptr, 16, CB_DEFAULT),
                 CardException);
    EXPECT_EQ(data, b.storage->readData(LiteBench::at(3), LiteBench::access(0x5A), 16,
                                        CB_DEFAULT));

    // The other blocks don't need the authentication of the reader, that wears the card.
    b.card->writes.clear();
    b.storage->readData(LiteBench::at(4), LiteBench::access(0x5A), 16, CB_DEFAULT);
    EXPECT_TRUE(b.card->writes.empty());
}

TEST(FeliCaLite, SimulatedIssuance)
{
    for (const bool isLiteS : {false, true})
    {
        LiteBench b(isLiteS);
        // The factory key isn't needed.
        b.lite->changeKey(LiteBench::key(0x11), 0x0102);
        EXPECT_EQ(0x0102, b.lite->getKeyVersion());
        EXPECT_EQ(ByteVector(16, 0x11), b.card->blocks[0x87]);

        auto configuration             = b.lite->readConfiguration();
        configuration.systemWritable   = false;
        configuration.ndef             = true;
        configuration.keyChangeWithMac = isLiteS;
        configuration.writableBlocks   = 0x7FFE;
        b.lite->writeConfiguration(configuration);
        b.card->powerOff();
        b.card->writes.clear();
        EXPECT_THROW(b.storage->writeData(LiteBench::at(0), nullptr, nullptr, DATA,
                                          CB_AUTOSWITCHAREA),
                     CardException);

        // What is closed stays closed.
        configuration.ndef = false;
        EXPECT_THROW(b.lite->writeConfiguration(configuration), CardException);
        EXPECT_TRUE(b.card->writes.empty());
        configuration.ndef           = true;
        configuration.writableBlocks = 0x7FFF;
        EXPECT_THROW(b.lite->writeConfiguration(configuration), CardException);

        b.card->writes.clear();
        if (!isLiteS)
        {
            EXPECT_THROW(b.storage->writeData(LiteBench::at(3), LiteBench::access(0x11),
                                              LiteBench::access(0x22), DATA,
                                              CB_AUTOSWITCHAREA),
                         CardException);
            continue;
        }
        b.storage->writeData(LiteBench::at(3), LiteBench::access(0x11),
                             LiteBench::access(0x22), DATA, CB_AUTOSWITCHAREA);
        EXPECT_EQ((std::vector<int>{0x103, 0x104, 0x187}), b.card->writes);
        EXPECT_EQ(ByteVector(16, 0x22), b.card->blocks[0x87]);
    }

    LiteBench b(false);
    auto configuration     = b.lite->readConfiguration();
    configuration.writeMac = 1;
    EXPECT_THROW(b.lite->writeConfiguration(configuration), std::invalid_argument);
}

TEST(FeliCaLite, AccessInfo)
{
    const auto a = std::dynamic_pointer_cast<FeliCaLiteAccessInfo>(
        FeliCaLiteSChip().createAccessInfo());
    ASSERT_TRUE(a);
    a->key = LiteBench::key(0x12);
    FeliCaLiteAccessInfo b;
    EXPECT_FALSE(*a == b);
    b.unSerialize(a->serialize(), "");
    EXPECT_TRUE(*a == b);
}

namespace
{
struct FeliCaConnectReader : SpringCardReaderUnit
{
    FeliCaConnectReader()
        : SpringCardReaderUnit("Test")
    {
    }

    /// What happens when a FeliCa card with this block 83h is connected.
    std::string connect(const ByteVector &deviceId)
    {
        setDataTransport(
            std::make_shared<FakeDataTransport>([deviceId](const ByteVector &apdu) {
                if (apdu[1] == 0xCA)
                    return concat({IDM, {0x90, 0x00}});
                if (apdu[1] == 0xB0)
                    return deviceId.empty() ? ByteVector{0x6A, 0x82}
                                            : concat({deviceId, {0x90, 0x00}});
                return ByteVector{0x90, 0x00};
            }));
        const auto chip = adjustChip(createChip("FeliCa"));
        EXPECT_EQ("FeliCa", chip->getGenericCardType());
        EXPECT_EQ(IDM, chip->getChipIdentifier());
        EXPECT_TRUE(std::dynamic_pointer_cast<FeliCaCommands>(chip->getCommands()));
        return chip->getCardType();
    }
};
}

TEST(FeliCaLite, IsDetectedWhenConnected)
{
    const auto reader = std::make_shared<FeliCaConnectReader>();
    const auto id     = [](unsigned char icType) {
        return concat({IDM, {0x00, icType}, ByteVector(6, 0xFF)});
    };
    EXPECT_EQ("FeliCaLite", reader->connect(id(0xF0)));
    EXPECT_EQ("FeliCaLiteS", reader->connect(id(0xF1)));
    EXPECT_EQ("FeliCaLiteS", reader->connect(id(0xF2)));
    EXPECT_EQ("FeliCa", reader->connect(id(0x20)));
    EXPECT_EQ("FeliCa", reader->connect({}));
    // Data of another card, not its identifier
    EXPECT_EQ("FeliCa", reader->connect(ByteVector(16, 0xF1)));
}

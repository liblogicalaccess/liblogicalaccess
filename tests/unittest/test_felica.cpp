#include <gtest/gtest.h>

#include <map>
#include <memory>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/felica/felicachip.hpp>
#include <logicalaccess/plugins/cards/felica/felicalocation.hpp>
#include <logicalaccess/plugins/cards/felica/nfctag3cardservice.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>
#include <logicalaccess/plugins/readers/pcsc/atrparser.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicaacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicascmcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicaspringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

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

#include <gtest/gtest.h>

#include <memory>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicascmcommands.hpp>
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

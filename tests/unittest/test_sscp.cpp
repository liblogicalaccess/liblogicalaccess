#include "fake_datatransport.hpp"

#include <gtest/gtest.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

#include <algorithm>
#include <set>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/readers/stidstr/commands/sscpcommands.hpp>
#include <logicalaccess/plugins/readers/stidstr/readercardadapters/stidstrreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/stidstr/stidstrledbuzzerdisplay.hpp>
#include <logicalaccess/plugins/readers/stidstr/stidstrreaderunit.hpp>
#include <logicalaccess/plugins/readers/stidstr/stidstrreaderunitconfiguration.hpp>

using namespace logicalaccess;

namespace
{
const ByteVector DEFAULT_KEY = {0xE7, 0x4A, 0x54, 0x0F, 0xA0, 0x7C, 0x4D, 0xB1,
                                0xB4, 0x64, 0x21, 0x12, 0x6D, 0xF7, 0xAD, 0x36};
const ByteVector ID_HOST   = {0x48, 0x6F, 0x07, 0xAD};
const ByteVector ID_READER = {0x53, 0x77, 0x07, 0xAD};

// With the default key, this random gives the session keys below.
const ByteVector RND_B   = {0xC8, 0xEE, 0x7C, 0x37, 0x5C, 0x21, 0xEA, 0xC5,
                          0x1B, 0xD9, 0x7C, 0x51, 0xC6, 0x9F, 0x39, 0x5B};
const ByteVector KEY_CAB = {0xDA, 0x45, 0x9E, 0x3A, 0xD2, 0x5F, 0x4D, 0xB3,
                            0x2F, 0xA0, 0xD4, 0x6E, 0x21, 0x73, 0x3E, 0x6A};
const ByteVector KEY_CBA = {0xB7, 0x4B, 0xBF, 0x74, 0x76, 0xD1, 0x47, 0x92,
                            0xF1, 0x2E, 0xF4, 0x8E, 0x13, 0x38, 0xF1, 0x27};
const ByteVector KEY_SAB = {0xD9, 0xD8, 0x31, 0x81, 0x31, 0x58, 0x87, 0x5D,
                            0xF2, 0x1B, 0x58, 0x7B, 0x89, 0x60, 0x6F, 0x5A};
const ByteVector KEY_SBA = {0x26, 0xB4, 0x44, 0xD8, 0xD2, 0xF0, 0x7B, 0x11,
                            0x94, 0xC4, 0x0E, 0xB1, 0x79, 0xD8, 0xD7, 0xCA};

ByteVector concat(std::initializer_list<ByteVector> parts)
{
    ByteVector out;
    for (const auto &part : parts)
        out.insert(out.end(), part.begin(), part.end());
    return out;
}

ByteVector aes(const ByteVector &key, const ByteVector &data, const ByteVector &iv, bool encrypt)
{
    ByteVector out(data.size() + 16);
    int len             = 0;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    EVP_CipherInit_ex(ctx, EVP_aes_128_cbc(), nullptr, key.data(), iv.data(), encrypt);
    EVP_CIPHER_CTX_set_padding(ctx, 0);
    EVP_CipherUpdate(ctx, out.data(), &len, data.data(), static_cast<int>(data.size()));
    EVP_CIPHER_CTX_free(ctx);
    out.resize(static_cast<size_t>(len));
    return out;
}

ByteVector hmac(const ByteVector &key, const ByteVector &data)
{
    ByteVector out(32);
    unsigned int len = 32;
    HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), data.data(), data.size(),
         out.data(), &len);
    return out;
}

ByteVector frame(uint8_t ctrl1, uint8_t ctrl2, const ByteVector &content)
{
    ByteVector f = {0x02, static_cast<uint8_t>(content.size() >> 8),
                    static_cast<uint8_t>(content.size()), ctrl1, ctrl2};
    f.insert(f.end(), content.begin(), content.end());
    uint16_t crc = 0xFFFF;
    for (size_t n = 1; n < f.size(); ++n)
    {
        crc = static_cast<uint16_t>(crc ^ (f[n] << 8));
        for (int i = 0; i < 8; ++i)
            crc = static_cast<uint16_t>((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    f.push_back(static_cast<uint8_t>(crc >> 8));
    f.push_back(static_cast<uint8_t>(crc));
    return f;
}

struct Answer
{
    ByteVector data;
    uint8_t code;
};

ByteVector sha256(const ByteVector &data)
{
    ByteVector out(32);
    SHA256(data.data(), data.size(), out.data());
    return out;
}

/// A SSCP v2 reader. With the default key, its session keys are the known ones.
class FakeReader
{
  public:
    struct Command
    {
        uint8_t type;
        uint16_t code;
        ByteVector data;
    };

    std::function<Answer(const Command &)> handler = [](const Command &) {
        return Answer{{}, 0};
    };
    std::vector<Command> commands;
    std::vector<uint32_t> counters;
    std::vector<ByteVector> ivs;
    int authentications = 0;
    ByteVector cab, cba, sab, sba;
    uint8_t keyIndex    = 0;
    ByteVector key      = DEFAULT_KEY;

    // Defects of the next answers
    bool wrongMac     = false;
    bool wrongCounter = false;
    uint16_t ackXor   = 0;

    ByteVector operator()(const ByteVector &f)
    {
        const ByteVector content(f.begin() + 5, f.end() - 2);
        EXPECT_EQ(frame(f[3], f[4], content), f);
        ctrl1_ = f[3];
        if (f[4] == 0x20)
            return authenticate(content);
        EXPECT_EQ(0x21, f[4]);

        if (f == lastFrame_) // Retransmission: nothing is executed again
            return lastAnswer_;

        const ByteVector iv(content.end() - 16, content.end());
        const ByteVector plain =
            aes(cab, ByteVector(content.begin(), content.end() - 16), iv, false);
        const size_t length = static_cast<size_t>((plain[7] << 8) | plain[8]);
        const ByteVector signedPart(plain.begin(), plain.begin() + 9 + length);
        EXPECT_EQ(hmac(sab, signedPart),
                  ByteVector(plain.begin() + 9 + length, plain.begin() + 41 + length));

        const uint32_t counter = (plain[0] << 24) | (plain[1] << 16) | (plain[2] << 8) | plain[3];
        EXPECT_GT(counter, counter_);
        counters.push_back(counter);
        ivs.push_back(iv);
        counter_ = counter + 1;

        const Command command = {plain[4], static_cast<uint16_t>((plain[5] << 8) | plain[6]),
                                 ByteVector(plain.begin() + 9, plain.begin() + 9 + length)};
        commands.push_back(command);
        const Answer answer = handler(command);
        lastFrame_          = f;
        lastAnswer_         = secure(command, answer);
        return lastAnswer_;
    }

  private:
    ByteVector authenticate(const ByteVector &content)
    {
        if (content.size() == 18)
        {
            ++authentications;
            keyIndex = content[0];
            const ByteVector t =
                concat({ID_READER, ID_HOST, ByteVector(content.begin() + 2, content.end()), RND_B});
            return frame(ctrl1_, 0x20, concat({t, hmac(key, t)}));
        }
        const ByteVector t = concat({ID_HOST, RND_B});
        EXPECT_EQ(concat({t, hmac(key, t)}), content);
        const ByteVector zero(16);
        const ByteVector w = aes(aes(key, key, zero, true), RND_B, zero, true);
        const ByteVector t1 =
            sha256(concat({{0, 0, 0, 0}, w, {0x02, 0x6A, 0x53, 0x82, 0xE6, 0x53}}));
        const ByteVector t2 = sha256(concat({{0, 0, 0, 1}, w, {0x02, 0x6A}}));
        cab.assign(t1.begin(), t1.begin() + 16);
        cba.assign(t1.begin() + 16, t1.end());
        sab.assign(t2.begin(), t2.begin() + 16);
        sba.assign(t2.begin() + 16, t2.end());
        counter_ = 0;
        lastFrame_.clear();
        return frame(ctrl1_, 0x20, {0, 0, 0, 0, 0x00, 0x08});
    }

    ByteVector secure(const Command &command, const Answer &answer)
    {
        const uint32_t counter = wrongCounter ? counter_ - 1 : counter_;
        const uint16_t ack     = command.code ^ ackXor;
        ByteVector plain       = {static_cast<uint8_t>(counter >> 24),
                            static_cast<uint8_t>(counter >> 16),
                            static_cast<uint8_t>(counter >> 8),
                            static_cast<uint8_t>(counter),
                            static_cast<uint8_t>(ack >> 8),
                            static_cast<uint8_t>(ack),
                            static_cast<uint8_t>(answer.data.size() >> 8),
                            static_cast<uint8_t>(answer.data.size())};
        plain = concat({plain, answer.data, {command.type, answer.code}});
        ByteVector mac = hmac(sba, plain);
        if (wrongMac)
            mac[31] ^= 1;
        plain = concat({plain, mac});
        plain.resize((plain.size() + 15) / 16 * 16, 0xA5);
        const ByteVector iv(16, static_cast<uint8_t>(counter));
        return frame(ctrl1_, 0x21, concat({aes(cba, plain, iv, true), iv}));
    }

    uint8_t ctrl1_    = 0;
    uint32_t counter_ = 0;
    ByteVector lastFrame_, lastAnswer_;
};

class SSCPTest : public ::testing::Test
{
  protected:
    SSCPTest()
        : transport(std::make_shared<FakeDataTransport>([this](const ByteVector &f) {
            if (silences > 0)
            {
                --silences;
                if (executed)
                    reader(f);
                return ByteVector();
            }
            ByteVector answer = reader(f);
            if (corruptions > 0)
            {
                --corruptions;
                answer[6] ^= 0x10;
            }
            return answer;
        }))
        , unit(std::make_shared<STidSTRReaderUnit>())
    {
        unit->setDataTransport(transport);
        unit->getSTidSTRConfiguration()->setProtocolVersion(STID_SSCP_V2);
    }

    void connect()
    {
        ASSERT_TRUE(unit->connectToReader());
        commands = unit->getSSCPCommands();
        reader.commands.clear();
        reader.counters.clear();
        reader.ivs.clear();
        transport->sent.clear();
    }

    void answer(const ByteVector &data, uint8_t code = 0)
    {
        reader.handler = [=](const FakeReader::Command &) { return Answer{data, code}; };
    }

    void expectLast(uint16_t code, const ByteVector &data, uint8_t type = 0)
    {
        ASSERT_FALSE(reader.commands.empty());
        EXPECT_EQ(type, reader.commands.back().type);
        EXPECT_EQ(code, reader.commands.back().code);
        EXPECT_EQ(data, reader.commands.back().data);
    }

    FakeReader reader;
    int silences    = 0;
    bool executed   = false; ///< The reader received the frames it did not answer
    int corruptions = 0;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<STidSTRReaderUnit> unit;
    std::shared_ptr<SSCPCommands> commands;
};
}

// ---- Session

TEST_F(SSCPTest, sessionKeysAndCommand)
{
    connect();
    EXPECT_EQ(1, reader.authentications);
    EXPECT_EQ(0x00, reader.keyIndex);
    EXPECT_EQ(KEY_CAB, reader.cab);
    EXPECT_EQ(KEY_CBA, reader.cba);
    EXPECT_EQ(KEY_SAB, reader.sab);
    EXPECT_EQ(KEY_SBA, reader.sba);
    commands->outputColor(SSCPColor::Red, 10, 0);
    expectLast(0x0050, {0x02, 0, 0, 0, 10, 0});
}

TEST_F(SSCPTest, keyIndex)
{
    unit->getSTidSTRConfiguration()->setKeyIndex(3);
    connect();
    EXPECT_EQ(0x83, reader.keyIndex);
    EXPECT_THROW(unit->getSTidSTRConfiguration()->setKeyIndex(32), LibLogicalAccessException);
}

TEST_F(SSCPTest, wrongReaderKey)
{
    reader.key[0] ^= 1;
    EXPECT_THROW(unit->connectToReader(), LibLogicalAccessException);
}

TEST_F(SSCPTest, countersAndIVs)
{
    connect();
    for (int i = 0; i < 4; ++i)
        commands->outputColor(SSCPColor::Off, 0, 0);
    EXPECT_EQ((std::vector<uint32_t>{1, 3, 5, 7}), reader.counters);
    EXPECT_EQ(4u, std::set<ByteVector>(reader.ivs.begin(), reader.ivs.end()).size());
}

TEST_F(SSCPTest, retransmitsTheSameFrame)
{
    connect();
    silences = 1;
    executed = true;
    commands->outputColor(SSCPColor::Off, 0, 0);
    ASSERT_EQ(2u, transport->sent.size());
    EXPECT_EQ(transport->sent[0], transport->sent[1]);
    EXPECT_EQ(1u, reader.commands.size());

    corruptions = 1;
    commands->outputColor(SSCPColor::Off, 0, 0);
    ASSERT_EQ(4u, transport->sent.size());
    EXPECT_EQ(transport->sent[2], transport->sent[3]);
    EXPECT_EQ(2u, reader.commands.size());
    EXPECT_EQ(1, reader.authentications);
}

TEST_F(SSCPTest, authenticatesAgainAfterSilence)
{
    connect();
    silences = 2;
    EXPECT_THROW(commands->outputColor(SSCPColor::Off, 0, 0), LibLogicalAccessException);
    EXPECT_EQ(2u, transport->sent.size());
    EXPECT_EQ(1, reader.authentications);

    commands->outputColor(SSCPColor::Off, 0, 0);
    EXPECT_EQ(2, reader.authentications);
    EXPECT_EQ(1u, reader.commands.size());
}

TEST_F(SSCPTest, rejectsForgedAnswers)
{
    connect();
    reader.wrongMac = true;
    answer({}, 0x07); // Must not be trusted
    try
    {
        commands->outputColor(SSCPColor::Off, 0, 0);
        FAIL();
    }
    catch (const CardException &)
    {
        FAIL() << "The status was used before the MAC";
    }
    catch (const LibLogicalAccessException &)
    {
    }
    EXPECT_EQ(1u, transport->sent.size()); // Not a transmission error

    reader.wrongMac     = false;
    reader.wrongCounter = true;
    answer({});
    EXPECT_THROW(commands->outputColor(SSCPColor::Off, 0, 0), LibLogicalAccessException);
    EXPECT_EQ(2, reader.authentications);

    reader.wrongCounter = false;
    commands->outputColor(SSCPColor::Off, 0, 0);
    EXPECT_EQ(3, reader.authentications);

    reader.ackXor = 1;
    EXPECT_THROW(commands->outputColor(SSCPColor::Off, 0, 0), LibLogicalAccessException);
}

TEST_F(SSCPTest, semanticErrorsKeepTheSession)
{
    connect();
    for (uint8_t code : {0x07, 0x08, 0x09, 0x0B, 0x0C, 0x10})
    {
        answer({}, code);
        EXPECT_THROW(commands->outputColor(SSCPColor::Off, 0, 0), CardException);
    }
    answer({});
    commands->outputColor(SSCPColor::Off, 0, 0);
    EXPECT_EQ(1, reader.authentications);
}

TEST_F(SSCPTest, changesTheKey)
{
    connect();
    const ByteVector key(16, 0x42);
    unit->ChangeReaderKeys({}, key);
    expectLast(0x0003, concat({{0x04}, key}));

    // The new key is used to open the next session.
    reader.key = key;
    silences   = 2;
    EXPECT_THROW(commands->outputColor(SSCPColor::Off, 0, 0), LibLogicalAccessException);
    commands->outputColor(SSCPColor::Off, 0, 0);
    EXPECT_EQ(2, reader.authentications);
    EXPECT_THROW(unit->ChangeReaderKeys(ByteVector(10), key), LibLogicalAccessException);
}

// ---- Discovery

TEST_F(SSCPTest, deviceCapabilities)
{
    connect();
    answer({0x11, 0x22, 0x33, 0x44, 1, 2, 3, 2, 2, 0, 1, 0, 0, 0, 0x04, 0, 0x0C, 0x04, 0xC2});
    const auto c = commands->getDeviceCapabilities();
    expectLast(0x0063, {});
    EXPECT_EQ((std::array<uint8_t, 3>{{0x11, 0x22, 0x33}}), c.manufacturer);
    EXPECT_EQ(0x44, c.model);
    EXPECT_EQ((std::array<uint8_t, 3>{{1, 2, 3}}), c.firmware);
    EXPECT_EQ(2, c.versionMajor);
    EXPECT_EQ(2, c.versionMinor);
    EXPECT_EQ(1, c.versionPatch);
    EXPECT_TRUE(c.has(SSCPCapability::HighFrequency));
    EXPECT_TRUE(c.has(SSCPCapability::Tamper));
    EXPECT_TRUE(c.has(SSCPCapability::SupervisedInputs));
    EXPECT_TRUE(c.has(SSCPCapability::BinaryUpload));
    EXPECT_FALSE(c.has(SSCPCapability::Inputs));
    EXPECT_FALSE(c.has(SSCPCapability::HostParameters));
}

TEST_F(SSCPTest, metadata)
{
    connect();
    answer({'S', 'N', '1'});
    EXPECT_EQ("SN1", unit->getReaderSerialNumber());
    expectLast(0x006A, {0x00, 0x00});
    answer({0x02, 0x00});
    EXPECT_EQ(512u, commands->getMaxCommandLength());
    expectLast(0x006A, {0x40, 0x02});
    answer({});
    EXPECT_EQ(264u, commands->getMaxCommandLength());
    answer({}, 0x07); // Older reader
    EXPECT_EQ(264u, commands->getMaxCommandLength());
    EXPECT_EQ("", unit->getReaderSerialNumber());
    answer({}, 0x09);
    EXPECT_THROW(commands->getMaxCommandLength(), CardException);
}

TEST_F(SSCPTest, countsFromCapabilities)
{
    connect();
    reader.handler = [](const FakeReader::Command &c) {
        if (c.code != 0x0063)
            return Answer{{}, 0x07};
        ByteVector data(19);
        data[17] = 0x02; // Outputs
        return Answer{data, 0};
    };
    EXPECT_EQ(1u, commands->getCount(SSCPMetadata::OutputCount));
    EXPECT_EQ(0u, commands->getCount(SSCPMetadata::TamperCount));
}

TEST_F(SSCPTest, hostParameter)
{
    connect();
    answer({0x13, 0x88});
    EXPECT_EQ(5000u, commands->pushHostParameter(SSCPHostParameter::SupervisionTimeout, 4999));
    expectLast(0x00EA, {0x02, 0, 0, 0x13, 0x87});
    EXPECT_THROW(commands->pushHostParameter(SSCPHostParameter::MaxAnswerLength, 100),
                 LibLogicalAccessException);
}

// ---- Cards

TEST_F(SSCPTest, apduWithPN532)
{
    unit->getSTidSTRConfiguration()->setAPDUTransport(STID_APDU_PN532);
    connect();
    STidSTRReaderCardAdapter adapter;
    adapter.setDataTransport(transport);
    answer({0x00, 0x06, 0x41, 0x00, 0xCA, 0xFE, 0x90, 0x00});
    EXPECT_EQ(ByteVector({0xCA, 0xFE, 0x90, 0x00}),
              adapter.sendCommand(ByteVector({0x00, 0xB0, 0x00, 0x00, 0x02})));
    expectLast(0x0014, {0x00, 0x07, 0x40, 0x01, 0x00, 0xB0, 0x00, 0x00, 0x02});
}

TEST_F(SSCPTest, transceiveAPDUByDefault)
{
    connect();
    STidSTRReaderCardAdapter adapter;
    adapter.setDataTransport(transport);
    answer({0x00, 0xCA, 0xFE, 0x90, 0x00});
    EXPECT_EQ(ByteVector({0xCA, 0xFE, 0x90, 0x00}),
              adapter.sendCommand(ByteVector({0x00, 0xB0, 0x00, 0x00, 0x02})));
    expectLast(0x005F, {0x00, 0x00, 0xB0, 0x00, 0x00, 0x02});
    for (uint8_t status : {0x01, 0x02})
    {
        answer({status});
        EXPECT_THROW(adapter.sendCommand(ByteVector({0x00, 0xB0, 0x00, 0x00, 0x02})),
                     CardException);
    }
}

TEST_F(SSCPTest, proximityCheck)
{
    const ByteVector macData = {0x01, 0x06, 0xA0, 0x07, 0xE4, 0xBC, 0x0A, 0xC4, 0x09, 0x3B,
                                0x87, 0xB6, 0x9D, 0xCD, 0xB7, 0xC6, 0xDE, 0x23, 0xC7, 0x37};
    const ByteVector mac1    = {0x49, 0x2B, 0x5A, 0x25, 0xD8, 0xCC, 0x9A, 0x8C};
    ByteVector mac2          = {0x5F, 0x13, 0x99, 0xDD, 0x72, 0x01, 0xD2, 0x98};
    connect();
    reader.handler = [&](const FakeReader::Command &c) {
        return Answer{c.code == 0x00F2 ? concat({{0x00}, macData}) : mac2, 0};
    };
    EXPECT_TRUE(commands->proximityCheck(ByteVector(16), 0x10, 8));
    ASSERT_EQ(2u, reader.commands.size());
    EXPECT_EQ(0x02, reader.commands[0].type);
    EXPECT_EQ(ByteVector({0x10, 0x08, 0x01}), reader.commands[0].data);
    expectLast(0x00F3, mac1, 0x02);

    mac2[7] ^= 1;
    EXPECT_FALSE(commands->proximityCheck(ByteVector(16), 0x10, 8));
    answer({0x01});
    EXPECT_FALSE(commands->proximityCheck(ByteVector(16)));
    EXPECT_THROW(commands->proximityCheckFirst(50, 3), LibLogicalAccessException);
}

TEST_F(SSCPTest, scanCardWithATS)
{
    connect();
    const ByteVector ats  = {0x06, 0x75, 0x77, 0x81, 0x02, 0x80};
    const ByteVector card = {0x01, 0x01, 0x03, 0x44, 0x20, 0x07, 1, 2, 3, 4, 5, 6, 7};
    for (const auto &suffix : {ats, concat({{0x06}, ats})})
    {
        answer(concat({card, suffix}));
        ASSERT_TRUE(unit->scanGlobal());
        EXPECT_EQ(ats, unit->getLastATS());
    }
    answer(concat({card, {0x09, 0x01}})); // Inconsistent: the card is still there
    EXPECT_TRUE(unit->scanGlobal());
    EXPECT_TRUE(unit->getLastATS().empty());
    answer({0x01, 0x01, 0x03, 0x44, 0x20, 0x07, 1, 2}); // Truncated
    EXPECT_FALSE(unit->scanGlobal());
}

TEST_F(SSCPTest, scanEvents)
{
    connect();
    std::vector<SSCPScanEvent> events;
    unit->setScanEventHandler([&](const SSCPScanEvent &e) { events.push_back(e); },
                              SSCP_SCAN_TAMPER | SSCP_SCAN_INPUTS | SSCP_SCAN_TOUCH);
    answer({0x09, 4, 0xE1, 0xF0, 0x5A, 0x4B});
    EXPECT_FALSE(unit->scanGlobal());
    EXPECT_EQ(0x8C, reader.commands.back().data[0] & 0x8C);
    answer({0x10, 0, 1});
    EXPECT_FALSE(unit->scanGlobal());
    answer({0x0F});
    EXPECT_FALSE(unit->scanGlobal());
    answer({0x12, 1, 0x00, 0xF0, 0x01, 0x40});
    EXPECT_FALSE(unit->scanGlobal());

    ASSERT_EQ(4u, events.size());
    EXPECT_EQ("10*#", events[0].keys);
    EXPECT_EQ((std::vector<bool>{false, true}), events[1].tampers);
    EXPECT_EQ(SSCPScanEventType::Inputs, events[2].type);
    EXPECT_TRUE(events[3].touched);
    EXPECT_EQ(240, events[3].x);
    EXPECT_EQ(320, events[3].y);

    answer({0x50, 1, 2, 0xAB, 0xCD, 1, 0, 5});
    const auto chip = unit->scanGlobal();
    ASSERT_TRUE(chip);
    EXPECT_EQ(ByteVector({0xAB, 0xCD}), chip->getChipIdentifier());
    EXPECT_THROW(sscp::parseUHFTags({1, 200, 0xAB}), LibLogicalAccessException);
    EXPECT_THROW(sscp::parseScanEvent(SSCPScanEventType::Keyboard, {1, 0x11}),
                 LibLogicalAccessException);
}

// ---- User feedback, inputs and outputs

TEST_F(SSCPTest, userFeedback)
{
    connect();
    commands->outputRGB(1, 2, 3, 4, 5, true);
    expectLast(0x0050, {0xC0, 1, 2, 3, 4, 5});
    commands->playSequence(SSCPSequence::AccessGranted, SSCPSequence::Ready, SSCP_SEQUENCE_SILENT);
    expectLast(0x006B, {0x01, 0x11, 0x01});
    commands->playSequence(SSCPSequence::FeedbackOff);
    expectLast(0x006B, {0x00, 0x7F});
    commands->showPicture(9, 4);
    expectLast(0x0078, {9, 4});
    EXPECT_THROW(commands->showPicture(10, 4), LibLogicalAccessException);
}

TEST_F(SSCPTest, ledBuzzerDisplay)
{
    connect();
    auto adapter = std::make_shared<STidSTRReaderCardAdapter>(STID_PM_NORMAL, STID_CMD_READER);
    adapter->setDataTransport(transport);
    STidSTRLEDBuzzerDisplay display;
    display.setReaderCardAdapter(adapter);
    display.setGreenLed(true);
    expectLast(0x0050, {0x01, 0, 0, 0, 0xFF, 0});
    display.setBuzzer(true);
    expectLast(0x0050, {0x01, 0, 0, 0, 0xFF, 0xFF});
}

TEST_F(SSCPTest, tampersInputsAndRelays)
{
    connect();
    commands->setTamperConfiguration({{true, 2, false}, {false, 0, false}});
    expectLast(0x000B, {1, 2, 0, 0});
    commands->setInputConfiguration(
        {SSCPInputSupervision::DoubleEOL, SSCPInputSupervision::Unchanged}, 1000, 2000, 22000);
    expectLast(0x006E, {0x00, 0x1E, 0x00, 0x3C, 0x02, 0x94, 2, 0});
    commands->setRelayConfiguration({{true, true}, {false, false}});
    expectLast(0x0055, {3, 0});
    commands->relayAction({5, SSCP_RELAY_UNCHANGED});
    expectLast(0x0056, {5, 0xFE});
    EXPECT_THROW(commands->relayAction({0x80}), LibLogicalAccessException);
    commands->relayActionEx({{1, 300}, {0, SSCP_RELAY_PERMANENT}});
    expectLast(0x006D, {1, 0x01, 0x2C, 0, 0xFF, 0xFF});
    EXPECT_THROW(commands->relayActionEx({{0, 0x8000}}), LibLogicalAccessException);

    answer({1, 2, 1, 0, 0, 0});
    const auto tampers = commands->getTamperStates();
    ASSERT_EQ(2u, tampers.size());
    EXPECT_TRUE(tampers[0].enabled && tampers[0].alert && !tampers[1].enabled);
    EXPECT_EQ(2, tampers[0].protection);

    answer({2, 0, 1});
    EXPECT_EQ((std::vector<bool>{false, true}), commands->getInputStates());
    EXPECT_EQ((std::vector<bool>{false, true}), commands->getRelayStates());
    expectLast(0x006C, {});
    answer({1, 0x4B});
    const auto inputs = commands->getInputStatesEx();
    ASSERT_EQ(1u, inputs.size());
    EXPECT_EQ(SSCPInputState::BrokenCircuit, inputs[0].state);
    EXPECT_EQ(SSCP_INPUT_CLOSED | SSCP_INPUT_BROKEN_CIRCUIT, inputs[0].notifications);
    answer({3, 0});
    EXPECT_THROW(commands->getInputStates(), LibLogicalAccessException);
}

// ---- Management

TEST_F(SSCPTest, uploadBinary)
{
    connect();
    ByteVector content(600), received;
    for (size_t i = 0; i < content.size(); ++i)
        content[i] = static_cast<uint8_t>(i * 7);
    int step       = 0;
    reader.handler = [&](const FakeReader::Command &c) {
        if (c.code == 0x006A)
            return Answer{{}, 0};
        EXPECT_LE(c.data.size(), 264u);
        const size_t header = c.data[0] == 0x01 ? 6 : 1;
        received.insert(received.end(), c.data.begin() + header, c.data.end());
        switch (step++)
        {
        case 0:
            EXPECT_EQ(ByteVector({0x01, 0x02, 0, 0, 0x02, 0x58}),
                      ByteVector(c.data.begin(), c.data.begin() + 6));
            return Answer{{0x24, 0, 1}, 0}; // Cooldown
        case 1: EXPECT_EQ(ByteVector({0x02}), c.data); return Answer{{0x03}, 0};
        case 2: return Answer{{0x23}, 0};
        case 3: return Answer{{0x08}, 0};
        case 4: EXPECT_EQ(ByteVector({0x02}), c.data); return Answer{{0x0A}, 0};
        default: ADD_FAILURE(); return Answer{{0x11}, 0};
        }
    };
    EXPECT_EQ(SSCPUploadResult::AcceptedAndReset,
              commands->uploadBinary(SSCPObjectType::Firmware, content));
    EXPECT_EQ(content, received);
}

TEST_F(SSCPTest, uploadBinaryStops)
{
    connect();
    uint8_t status = 0x07;
    reader.handler = [&](const FakeReader::Command &c) {
        return c.code == 0x006A ? Answer{{}, 0} : Answer{{c.data[0] == 5 ? uint8_t(6) : status}, 0};
    };
    EXPECT_EQ(SSCPUploadResult::AlreadyUpToDate,
              commands->uploadBinary(SSCPObjectType::Firmware, ByteVector(1000)));
    expectLast(0x00EB, {0x05});
    status = 0x18;
    EXPECT_THROW(commands->uploadBinary(SSCPObjectType::Firmware, ByteVector(10)),
                 LibLogicalAccessException);
    status = 0x08;
    EXPECT_THROW(commands->uploadBinary(SSCPObjectType::Firmware, ByteVector(10),
                                        std::chrono::seconds(0)),
                 LibLogicalAccessException);
    expectLast(0x00EB, {0x05});
}

TEST_F(SSCPTest, manufacturerCommand)
{
    connect();
    answer({9, 8});
    EXPECT_EQ(ByteVector({9, 8}),
              commands->manufacturerCommand({{0xFF, 0xFF, 0xFF}}, {0xFF, 9, 8}));
    expectLast(0x00EE, {0xFF, 0xFF, 0xFF, 0xFF, 9, 8});
}

// ---- SSCP v1 has to stay as it is, except for PN532Direct

TEST(SSCPv1, desfireWithPN532Direct)
{
    auto transport = std::make_shared<FakeDataTransport>([](const ByteVector &f) {
        return frame(f[3], f[4], {f[7], f[8], 0x00, 0x06, 0x00, 0x04, 0x41, 0x00, 0x91, 0x00,
                                  0x00, 0x00});
    });
    auto unit = std::make_shared<STidSTRReaderUnit>();
    unit->setDataTransport(transport);
    auto config = unit->getSTidSTRConfiguration();
    config->setPN532Direct(true);
    config->setAPDUTransport(STID_APDU_TRANSCEIVE); // Not with v1
    EXPECT_EQ(STID_APDU_PN532, config->getAPDUTransport());
    ASSERT_TRUE(unit->connectToReader());

    unit->getDefaultSTidSTRReaderCardAdapter(); // As done by any scan, before the chip
    auto chip = unit->createChip("DESFire");
    ASSERT_TRUE(chip && chip->getCommands());
    EXPECT_EQ(ByteVector({0x91, 0x00}),
              chip->getCommands()->getReaderCardAdapter()->sendCommand(
                  ByteVector({0x90, 0x6A, 0x00, 0x00, 0x00})));
    ASSERT_EQ(1u, transport->sent.size());
    EXPECT_EQ(frame(0x00, 0x00, {0, 0, 0x00, 0x14, 0xAA, 0x55, 0x00, 0x09, 0x00, 0x07, 0x40,
                                 0x01, 0x90, 0x6A, 0x00, 0x00, 0x00}),
              transport->sent[0]);
}

TEST(SSCPv1, plainFrames)
{
    auto transport = std::make_shared<FakeDataTransport>([](const ByteVector &f) {
        // ACK, length, data, type, status
        return frame(f[3], f[4], {f[7], f[8], 0x00, 0x00, 0x00, 0x00});
    });
    auto unit = std::make_shared<STidSTRReaderUnit>();
    unit->setDataTransport(transport);
    ASSERT_TRUE(unit->connectToReader());
    EXPECT_THROW(unit->getSSCPCommands(), LibLogicalAccessException);
    EXPECT_EQ("", unit->getReaderSerialNumber());
    EXPECT_TRUE(transport->sent.empty());

    STidSTRLEDBuzzerDisplay display;
    display.setReaderCardAdapter(unit->getDefaultSTidSTRReaderCardAdapter());
    display.setRedLed(true);
    ASSERT_EQ(1u, transport->sent.size());
    EXPECT_EQ(frame(0x00, 0x00, {0, 0, 0x00, 0x07, 0xAA, 0x55, 0, 3, 2, 0xFF, 0}),
              transport->sent[0]);
    display.setBuzzer(true); // Still does nothing
    EXPECT_EQ(1u, transport->sent.size());
}

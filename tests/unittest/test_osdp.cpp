#include "fake_datatransport.hpp"

#include <gtest/gtest.h>
#include <openssl/evp.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/readers/osdp/osdpcommands.hpp>
#include <logicalaccess/plugins/readers/osdp/osdplcddisplay.hpp>
#include <logicalaccess/plugins/readers/osdp/osdpledbuzzerdisplay.hpp>
#include <logicalaccess/plugins/readers/osdp/osdpreaderunit.hpp>
#include <logicalaccess/plugins/readers/osdp/readercardadapters/osdpbufferparser.hpp>
#include <logicalaccess/plugins/readers/osdp/readercardadapters/osdpreadercardadapter.hpp>

using namespace logicalaccess;

namespace
{
const ByteVector SCBK   = {0xC1, 0x8A, 0x12, 0x50, 0x7E, 0xF2, 0x71, 0xFE,
                         0xD4, 0x82, 0x0E, 0xD7, 0x51, 0x28, 0xEF, 0x4E};
const ByteVector SCBK_D = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37,
                           0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F};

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

ByteVector ecb(const ByteVector &key, const ByteVector &data)
{
    ByteVector out;
    for (size_t i = 0; i < data.size(); i += 16)
    {
        auto block = aes(key, ByteVector(data.begin() + i, data.begin() + i + 16),
                         ByteVector(16), true);
        out.insert(out.end(), block.begin(), block.end());
    }
    return out;
}

ByteVector concat(const ByteVector &a, const ByteVector &b)
{
    ByteVector out(a);
    out.insert(out.end(), b.begin(), b.end());
    return out;
}

ByteVector inverted(ByteVector v)
{
    for (auto &b : v)
        b = static_cast<uint8_t>(~b);
    return v;
}

void appendCrc(ByteVector &packet)
{
    uint16_t crc = 0x1D0F;
    for (uint8_t b : packet)
    {
        crc = static_cast<uint16_t>(crc ^ (b << 8));
        for (int i = 0; i < 8; ++i)
            crc = static_cast<uint16_t>((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    packet.push_back(static_cast<uint8_t>(crc & 0xff));
    packet.push_back(static_cast<uint8_t>(crc >> 8));
}

struct Reply
{
    uint8_t code;
    ByteVector data;
};

/// A reader, with its own implementation of the secure channel.
class FakeReader
{
  public:
    struct Command
    {
        uint8_t code;
        uint8_t security; ///< Type of the security block, 0 if none
        ByteVector data;
    };

    std::function<Reply(const Command &)> handler = [](const Command &) { return Reply{0x40, {}}; };
    std::vector<Command> commands;
    bool defaultKeyOnly = false;
    bool plainAnswers   = false; ///< Answers without the secure channel
    uint8_t address     = 0;

    ByteVector operator()(const ByteVector &p)
    {
        ByteVector check(p.begin(), p.end() - 2);
        appendCrc(check);
        EXPECT_EQ(check, p);
        EXPECT_EQ(0x53, p[0]);
        EXPECT_EQ(p.size(), static_cast<size_t>(p[2] | (p[3] << 8)));
        address           = p[1];
        const uint8_t seq = p[4] & 0x03;
        size_t index      = 5, end = p.size() - 2;
        Command command{0, 0, {}};
        uint8_t keyType = 0;
        if (p[4] & 0x08)
        {
            command.security = p[6];
            keyType          = p[7];
            index += p[5];
        }
        command.code = p[index++];
        if (command.security >= 0x15)
        {
            end -= 4;
            cmac = mac(ByteVector(p.begin(), p.begin() + end), rmac);
            EXPECT_EQ(ByteVector(cmac.begin(), cmac.begin() + 4),
                      ByteVector(p.begin() + end, p.end() - 2));
        }
        command.data.assign(p.begin() + index, p.begin() + end);
        if (command.security == 0x17)
        {
            command.data = aes(senc, command.data, inverted(rmac), false);
            while (!command.data.empty() && command.data.back() == 0)
                command.data.pop_back();
            command.data.pop_back(); // 0x80
        }
        commands.push_back(command);

        if (command.code == 0x76)
            return challenge(command, keyType, seq);
        if (command.code == 0x77)
        {
            EXPECT_EQ(ecb(senc, concat(pdRandom, cpRandom)), command.data);
            rmac = ecb(smac2, ecb(smac1, command.data));
            return packet(seq, 0x14, {0x01}, 0x78, rmac);
        }

        const Reply reply = handler(command);
        if (reply.code == 0x79) // Busy: no security, sequence 0
            return packet(0, 0, {}, reply.code, {});
        if (command.security < 0x15 || plainAnswers)
            return packet(seq, 0, {}, reply.code, reply.data);
        return packet(seq, reply.data.empty() ? 0x16 : 0x18, {}, reply.code, reply.data);
    }

  private:
    ByteVector challenge(const Command &command, uint8_t keyType, uint8_t seq)
    {
        if (defaultKeyOnly)
            keyType = 0;
        const ByteVector &key = keyType ? SCBK : SCBK_D;
        cpRandom              = command.data;
        pdRandom              = {1, 2, 3, 4, 5, 6, 7, 8};
        auto derive           = [&](uint8_t type) {
            ByteVector block = {0x01, type};
            block.insert(block.end(), cpRandom.begin(), cpRandom.begin() + 6);
            block.resize(16);
            return ecb(key, block);
        };
        smac1 = derive(0x01);
        smac2 = derive(0x02);
        senc  = derive(0x82);
        return packet(seq, 0x12, {keyType}, 0x76,
                      concat(concat(ByteVector(8, 0xAA), pdRandom),
                             ecb(senc, concat(cpRandom, pdRandom))));
    }

    ByteVector mac(ByteVector data, ByteVector iv) const
    {
        if (data.size() % 16)
        {
            data.push_back(0x80);
            data.resize((data.size() + 15) / 16 * 16);
        }
        if (data.size() > 16)
        {
            auto c = aes(smac1, ByteVector(data.begin(), data.end() - 16), iv, true);
            iv.assign(c.end() - 16, c.end());
        }
        return aes(smac2, ByteVector(data.end() - 16, data.end()), iv, true);
    }

    ByteVector packet(uint8_t seq, uint8_t security, const ByteVector &securityData, uint8_t code,
                      ByteVector data)
    {
        ByteVector p = {0x53, static_cast<uint8_t>(address | 0x80), 0, 0,
                        static_cast<uint8_t>(seq | 0x04 | (security ? 0x08 : 0))};
        if (security)
        {
            p.push_back(static_cast<uint8_t>(securityData.size() + 2));
            p.push_back(security);
            p.insert(p.end(), securityData.begin(), securityData.end());
        }
        p.push_back(code);
        if (security == 0x18)
        {
            data.push_back(0x80);
            data.resize((data.size() + 15) / 16 * 16);
            data = aes(senc, data, inverted(cmac), true);
        }
        p.insert(p.end(), data.begin(), data.end());
        const size_t size = p.size() + (security >= 0x15 ? 4 : 0) + 2;
        p[2]              = static_cast<uint8_t>(size & 0xff);
        p[3]              = static_cast<uint8_t>(size >> 8);
        if (security >= 0x15)
        {
            rmac = mac(p, cmac);
            p.insert(p.end(), rmac.begin(), rmac.begin() + 4);
        }
        appendCrc(p);
        return p;
    }

    ByteVector cpRandom, pdRandom, smac1, smac2, senc, rmac, cmac;
};

class OSDPTest : public ::testing::Test
{
  protected:
    OSDPTest()
        : transport(std::make_shared<FakeDataTransport>([this](const ByteVector &p) {
            if (silences > 0)
            {
                --silences;
                return ByteVector();
            }
            return reader(p);
        }))
        , unit(std::make_shared<OSDPReaderUnit>())
        , commands(unit->getOSDPCommands())
    {
        unit->setDataTransport(transport);
        unit->getOSDPConfiguration()->setTransparentMode(false);
    }

    void connect()
    {
        ASSERT_TRUE(unit->connectToReader());
        reader.commands.clear();
        transport->sent.clear();
    }

    const FakeReader::Command &last() const { return reader.commands.back(); }

    void answer(uint8_t code, const ByteVector &data)
    {
        reader.handler = [=](const FakeReader::Command &) { return Reply{code, data}; };
    }

    FakeReader reader;
    int silences = 0;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<OSDPReaderUnit> unit;
    std::shared_ptr<OSDPCommands> commands;
};

TEST_F(OSDPTest, securesCommandsWithAndWithoutData)
{
    connect();
    commands->poll();
    EXPECT_EQ(0x15, last().security);
    EXPECT_TRUE(last().data.empty());

    commands->keepActive(0x1234);
    EXPECT_EQ(0x17, last().security);
    EXPECT_EQ(0xA7, last().code);
    EXPECT_EQ(ByteVector({0x34, 0x12}), last().data);
}

TEST_F(OSDPTest, sequenceNumberSkipsZero)
{
    connect();
    for (int i = 0; i < 8; ++i)
        commands->poll();
    for (size_t i = 0; i < transport->sent.size(); ++i)
        EXPECT_NE(0, transport->sent[i][4] & 0x03) << i;
}

TEST_F(OSDPTest, defaultKeyOnlyInInstallMode)
{
    reader.defaultKeyOnly = true;
    EXPECT_THROW(unit->connectToReader(), LibLogicalAccessException);

    unit->getOSDPConfiguration()->setInstallMode(true);
    connect();
    commands->poll();
    EXPECT_EQ(0x15, last().security);
}

TEST_F(OSDPTest, receivesLongData)
{
    connect();
    for (size_t size : {127u, 128u, 255u, 256u, 700u})
    {
        ByteVector data(size, 0x5A);
        answer(0x49, data);
        EXPECT_EQ(data, commands->inputStatus()) << size;
    }
}

TEST_F(OSDPTest, rejectsUnsecuredAnswers)
{
    connect();
    reader.plainAnswers = true;
    answer(0x50, {0, 0, 8, 0, 0x42});
    bool card = false;
    commands->setCardEventHandler([&](uint8_t, ByteVector, uint16_t) { card = true; });
    EXPECT_THROW(commands->poll(), LibLogicalAccessException);
    EXPECT_FALSE(card);
}

TEST_F(OSDPTest, unsecuredNakKeepsTheSession)
{
    connect();
    reader.plainAnswers = true;
    answer(0x41, {0x03});
    EXPECT_THROW(commands->keepActive(1), LibLogicalAccessException);

    reader.plainAnswers = false;
    answer(0x40, {});
    EXPECT_EQ(OSDP_ACK, commands->poll()->getCommandsType());
}

TEST_F(OSDPTest, rejectsTamperedAnswers)
{
    connect();
    auto honest = std::make_shared<FakeDataTransport>([this](const ByteVector &p) {
        auto answer = reader(p);
        answer.resize(answer.size() - 2);
        answer.back() ^= 0x01; // Last byte of the MAC
        appendCrc(answer);
        return answer;
    });
    commands->getReaderCardAdapter()->setDataTransport(honest);
    EXPECT_THROW(commands->poll(), LibLogicalAccessException);
}

TEST_F(OSDPTest, busyResendsTheSameCommand)
{
    connect();
    int calls = 0;
    // The reader does not run the command while busy, so its session does not change.
    transport = std::make_shared<FakeDataTransport>([&](const ByteVector &p) {
        if (++calls < 3)
        {
            ByteVector busy = {0x53, 0x80, 0x08, 0x00, 0x04, 0x79};
            appendCrc(busy);
            return busy;
        }
        return reader(p);
    });
    commands->getReaderCardAdapter()->setDataTransport(transport);
    EXPECT_EQ(OSDP_ACK, commands->poll()->getCommandsType());
    ASSERT_EQ(3u, transport->sent.size());
    EXPECT_EQ(transport->sent[0], transport->sent[1]);
    EXPECT_EQ(transport->sent[0], transport->sent[2]);
    EXPECT_EQ(OSDP_ACK, commands->poll()->getCommandsType());
}

TEST_F(OSDPTest, repeatsOnceWithoutAnswerExceptCardCommands)
{
    connect();
    silences = 1;
    EXPECT_EQ(OSDP_ACK, commands->poll()->getCommandsType());
    ASSERT_EQ(2u, transport->sent.size());
    EXPECT_EQ(transport->sent[0], transport->sent[1]);

    transport->sent.clear();
    silences = 1;
    EXPECT_ANY_THROW(commands->sendTransparentCommand({0x00, 0xA4}));
    EXPECT_EQ(1u, transport->sent.size());
}

TEST_F(OSDPTest, parsesIdentification)
{
    connect();
    answer(0x45, {0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x78, 0x56, 0x34, 0x12, 0x03, 0x04, 0x05});
    const auto id = commands->pdID();
    EXPECT_EQ(0xAA, id.vendorCode1);
    EXPECT_EQ(0xCC, id.vendorCode3);
    EXPECT_EQ(0x01, id.modelNumber);
    EXPECT_EQ(0x12345678u, id.serialNumber);
    EXPECT_EQ(0x03, id.firmwareMajor);
    EXPECT_EQ(0x05, id.firmwareBuild);
    EXPECT_EQ("12345678", unit->getReaderSerialNumber());
}

TEST_F(OSDPTest, parsesEveryCapability)
{
    connect();
    answer(0x46, {9, 1, 1, 10, 0x00, 0x02});
    const auto caps = commands->pdCAP();
    ASSERT_EQ(2u, caps.size());
    EXPECT_EQ(9, caps[0].functionCode);
    EXPECT_EQ(10, caps[1].functionCode);
    EXPECT_EQ(512, commands->getReceiveBufferSize());
}

TEST_F(OSDPTest, buildsLedBuzzerTextAndOutputs)
{
    unit->getOSDPConfiguration()->setRS485Address(5);
    connect();
    EXPECT_EQ(5, reader.address);

    unit->getLEDBuzzerDisplay()->setBuzzer(true);
    EXPECT_EQ(0x6A, last().code);
    EXPECT_EQ(ByteVector({0, 2, 10, 0, 1}), last().data);

    unit->getLEDBuzzerDisplay()->setGreenLed(true);
    EXPECT_EQ(0x69, last().code);
    ASSERT_EQ(14u, last().data.size());
    EXPECT_EQ(0, last().data[0]);

    unit->getLCDDisplay()->setMessage(std::string(32, 'a') + "bc");
    EXPECT_EQ(0x6B, last().code);
    EXPECT_EQ(ByteVector({0, 1, 0, 2, 1, 2, 'b', 'c'}), last().data);

    commands->output({{0, OutputControlCode::TemporaryOn, 0x0102},
                      {1, OutputControlCode::PermanentOffAbort, 0}});
    EXPECT_EQ(0x68, last().code);
    EXPECT_EQ(ByteVector({0, 5, 2, 1, 1, 1, 0, 0}), last().data);
}

TEST_F(OSDPTest, statusRequestsHaveNoData)
{
    connect();
    answer(0x48, {1, 0});
    EXPECT_EQ(1, commands->localStatus().tamperStatus);
    EXPECT_TRUE(last().data.empty());
    answer(0x4B, {2, 0});
    EXPECT_EQ(ReaderTamperStatus::Tamper, commands->readerTamperStatus());
    EXPECT_TRUE(last().data.empty());
}

TEST_F(OSDPTest, dispatchesPollEvents)
{
    connect();
    ByteVector inputs, outputs, readers;
    s_manufacturer manufacturer;
    commands->setInputEventHandler([&](const ByteVector &v) { inputs = v; });
    commands->setOutputEventHandler([&](const ByteVector &v) { outputs = v; });
    commands->setReaderTamperEventHandler([&](const ByteVector &v) { readers = v; });
    commands->setManufacturerEventHandler([&](const s_manufacturer &m) { manufacturer = m; });

    answer(0x49, {0, 1});
    commands->poll();
    answer(0x4A, {1});
    commands->poll();
    answer(0x4B, {2});
    commands->poll();
    answer(0x90, {1, 2, 3, 0x42});
    commands->poll();
    EXPECT_EQ(ByteVector({0, 1}), inputs);
    EXPECT_EQ(ByteVector({1}), outputs);
    EXPECT_EQ(ByteVector({2}), readers);
    EXPECT_EQ(3, manufacturer.vendorCode[2]);
    EXPECT_EQ(ByteVector({0x42}), manufacturer.data);
}

TEST_F(OSDPTest, cardEventsWhateverTheReaderNumber)
{
    unit->getOSDPConfiguration()->setRS485Address(3);
    unit->getOSDPConfiguration()->setVisualFeedback(false);
    unit->setCardType("GenericTag");
    connect();
    answer(0x50, {0, 0, 32, 0, 1, 2, 3, 4});
    EXPECT_TRUE(unit->waitInsertion(500));

    answer(0x53, {1, 2, '4', '2'});
    EXPECT_TRUE(unit->waitKeypadInputs(500));
    EXPECT_EQ(ByteVector({'4', '2'}), unit->getLastKeypadInputs());

    answer(0xB1, {1, 1, 0, 0}); // Card not present any more
    EXPECT_TRUE(unit->waitRemoval(500));
}

TEST_F(OSDPTest, cardInformationReport)
{
    connect();
    ByteVector csn;
    commands->setCardEventHandler([&](uint8_t, ByteVector data, uint16_t) { csn = data; });
    answer(0xB1, {0, 2, 0, 1, 4, 2, 1, 2, 3, 4, 0x75, 0x77});
    commands->poll();
    EXPECT_EQ(ByteVector({1, 2, 3, 4}), csn);
    answer(0xB1, {0, 2, 0, 1, 0, 4, 5, 6, 7, 8}); // Length in the second field only
    commands->poll();
    EXPECT_EQ(ByteVector({5, 6, 7, 8}), csn);
}

TEST_F(OSDPTest, biometricTemplateLongerThan255)
{
    connect();
    s_bioreadr received = {};
    commands->setBioReadEventHandler([&](s_bioreadr &r) { received = r; });
    answer(0x57, concat({0, 0, 1, 90, 0x2C, 0x01}, ByteVector(300, 0x33)));
    commands->poll();
    EXPECT_EQ(300, received.bioLength);
    EXPECT_EQ(0x33, received.bioTemplate[299]);
}

TEST_F(OSDPTest, apduAnswerComesWithALaterPoll)
{
    connect();
    int polls      = 0;
    reader.handler = [&](const FakeReader::Command &c) {
        if (c.code == 0x60 && ++polls == 3)
            return Reply{0xB1, concat({1, 2, 0, 0}, concat(ByteVector(200, 0x11), {0x90, 0x00}))};
        return Reply{0x40, {}};
    };
    OSDPReaderCardAdapter adapter(commands, 0, nullptr);
    const auto answer = adapter.sendCommand({0x00, 0xB0, 0x00, 0x00, 0xC8}, -1);
    EXPECT_EQ(202u, answer.size());
    EXPECT_EQ(ByteVector({1, 1, 0, 0x00, 0xB0, 0x00, 0x00, 0xC8}), reader.commands.front().data);
}

TEST_F(OSDPTest, selectsTheModeOfTheReader)
{
    uint8_t mode   = 1;
    reader.handler = [&](const FakeReader::Command &c) {
        if (c.code == 0xA1 && c.data == ByteVector({0, 1}))
            return Reply{0xB1, {0, 1, mode, 0}};
        if (c.code == 0xA1)
        {
            EXPECT_EQ(4u, c.data.size());
            mode = c.data[2];
        }
        return Reply{0x40, {}};
    };
    ASSERT_TRUE(unit->connectToReader()); // Left in transparent mode by somebody else
    EXPECT_EQ(ByteVector({0, 2, 0, 0}), last().data);
    EXPECT_EQ(0, mode);

    unit->getOSDPConfiguration()->setTransparentMode(true);
    ASSERT_TRUE(unit->connectToReader());
    EXPECT_EQ(ByteVector({0, 2, 1, 0}), last().data);
    ASSERT_TRUE(unit->connectToReader()); // Nothing to change
    EXPECT_EQ(ByteVector({0, 1}), last().data);
    unit->getOSDPConfiguration()->setTransparentMode(false);
}

namespace
{
ByteVector fragment(const ByteVector &message, size_t offset, size_t length)
{
    ByteVector f = {uint8_t(message.size()), uint8_t(message.size() >> 8),
                    uint8_t(offset),         uint8_t(offset >> 8),
                    uint8_t(length),         uint8_t(length >> 8)};
    f.insert(f.end(), message.begin() + offset, message.begin() + offset + length);
    return f;
}

ByteVector counted(size_t size)
{
    ByteVector v(size);
    for (size_t i = 0; i < size; ++i)
        v[i] = static_cast<uint8_t>(i * 3);
    return v;
}
}

TEST_F(OSDPTest, readsMultiPartPIVData)
{
    connect();
    const ByteVector object = counted(300);
    ByteVector inputs;
    commands->setInputEventHandler([&](const ByteVector &v) { inputs = v; });
    int step       = 0;
    reader.handler = [&](const FakeReader::Command &c) {
        EXPECT_EQ(step == 0 ? 0xA3 : 0x60, c.code);
        switch (step++)
        {
        case 0: return Reply{0x40, {}};
        case 1: return Reply{0x80, fragment(object, 0, 100)};
        case 2: return Reply{0x49, {1}}; // An event in between
        case 3: return Reply{0x80, fragment(object, 0, 100)}; // Repeated
        case 4: return Reply{0x80, fragment(object, 100, 150)};
        default: return Reply{0x80, fragment(object, 250, 50)};
        }
    };
    s_pivdata request = {0x5F, 0xC1, 0x02, 7, 0};
    EXPECT_EQ(object, commands->readPIVData(request));
    EXPECT_EQ(ByteVector({0x5F, 0xC1, 0x02, 7, 0, 0}), reader.commands.front().data);
    EXPECT_EQ(ByteVector({1}), inputs);

    answer(0x80, fragment(object, 0, 300));
    request.dataOffset = 0x0102;
    EXPECT_EQ(object, commands->readPIVData(request));
    EXPECT_EQ(ByteVector({0x5F, 0xC1, 0x02, 7, 0x02, 0x01}), last().data);
    request.shortOffset = true;
    EXPECT_THROW(commands->readPIVData(request), LibLogicalAccessException);
    request.dataOffset = 0x02;
    EXPECT_EQ(object, commands->readPIVData(request));
    EXPECT_EQ(ByteVector({0x5F, 0xC1, 0x02, 7, 0x02}), last().data);
}

TEST_F(OSDPTest, readsPIVObject)
{
    connect();
    const ByteVector guid = counted(16);
    // The value only, the element, then the whole object
    for (const auto &reply : {guid, concat({0x34, 16}, guid),
                              concat({0x53, 20}, concat(concat({0x34, 16}, guid), {0xFE, 0}))})
    {
        answer(0x80, fragment(reply, 0, reply.size()));
        const auto object = commands->readPIVObject(PIV_OBJECT_CHUID, PIV_TAG_GUID);
        EXPECT_EQ(ByteVector({0x5F, 0xC1, 0x02, 0x34, 0, 0}), last().data);
        EXPECT_EQ(guid, object.getGUID());
    }
}

TEST_F(OSDPTest, rejectsBadMultiPartMessages)
{
    connect();
    const ByteVector object = counted(100);
    ByteVector tooLong      = fragment(object, 0, 50);
    tooLong[4]              = 90; // More than what is there
    ByteVector overflow     = fragment(object, 0, 50);
    overflow[0]             = 20;
    const s_pivdata request = {0x5F, 0xC1, 0x02, 7, 0};
    for (const auto &bad : {fragment(object, 50, 50), tooLong, overflow,
                            ByteVector({100, 0, 100, 0, 0, 0}), ByteVector({1, 2})})
    {
        reader.handler = [&](const FakeReader::Command &c) {
            return c.code == 0xA2 ? Reply{0x40, {}} : Reply{0x80, bad};
        };
        EXPECT_THROW(commands->readPIVData(request), LibLogicalAccessException);
        EXPECT_EQ(0xA2, last().code); // Aborted
    }
    answer(0x40, {});
    EXPECT_THROW(commands->readPIVData(request, std::chrono::milliseconds(50)),
                 LibLogicalAccessException);
    EXPECT_EQ(0xA2, last().code);
    answer(0x41, {0x03});
    EXPECT_THROW(commands->readPIVData(request), LibLogicalAccessException);
}

TEST_F(OSDPTest, authenticatesTheCard)
{
    connect();
    const ByteVector challenge = counted(256);
    const ByteVector response  = counted(20);
    for (bool countReferences : {true, false})
    {
        ByteVector received;
        size_t total   = 0;
        reader.handler = [&](const FakeReader::Command &c) {
            if (c.code == 0x62)
                return Reply{0x41, {3}};
            if (c.code == 0x60)
                return Reply{0x82, fragment(response, 0, 20)};
            EXPECT_EQ(0xA5, c.code);
            total               = c.data[0] | (c.data[1] << 8);
            const size_t offset = c.data[2] | (c.data[3] << 8);
            const size_t length = c.data[4] | (c.data[5] << 8);
            const size_t extra  = offset == 0 && !countReferences ? 2 : 0;
            EXPECT_EQ(6 + extra + length, c.data.size());
            EXPECT_EQ(offset, received.empty() || countReferences ? received.size()
                                                                  : received.size() - 2);
            received.insert(received.end(), c.data.begin() + 6, c.data.end());
            return Reply{0x40, {}};
        };
        transport->sent.clear();
        EXPECT_EQ(response, commands->challengeAuthenticate(
                                {0x07, 0x9E}, challenge, std::chrono::seconds(1),
                                countReferences));
        EXPECT_EQ(countReferences ? 258u : 256u, total);
        EXPECT_EQ(concat({0x07, 0x9E}, challenge), received);
        for (const auto &packet : transport->sent)
            EXPECT_LE(packet.size(), 128u);
    }

    reader.handler = [&](const FakeReader::Command &c) {
        return c.code == 0xA4 ? Reply{0x81, fragment(response, 0, 20)} : Reply{0x41, {3}};
    };
    EXPECT_EQ(response, commands->generalAuthenticate({0x07, 0x9E}, {1, 2, 3}));
    EXPECT_EQ(ByteVector({5, 0, 0, 0, 5, 0, 0x07, 0x9E, 1, 2, 3}), last().data);
}

TEST_F(OSDPTest, securePINEntry)
{
    connect();
    int polls      = 0;
    reader.handler = [&](const FakeReader::Command &c) {
        return c.code == 0x60 && ++polls == 2 ? Reply{0xB1, {1, 3, 0, 0x55, 1}}
                                              : Reply{0x40, {}};
    };
    const s_pin_entry entry = {0,    15, 5,      0x82, 0x08,      0x00,
                               4,    8,  2,      1,    0x040C,    0,
                               {{0, 0, 0}}, {0x00, 0x20, 0x00, 0x80, 0x01, 0xFF}};
    const auto result = commands->enterPIN(entry);
    EXPECT_EQ(0x55, result.status);
    EXPECT_EQ(1, result.tries);
    EXPECT_EQ(ByteVector({1, 3, 0, 15, 5, 0x82, 0x08, 0x00, 4, 8, 2, 1, 0x04, 0x0C, 0, 0, 0, 0,
                          0, 6, 0x00, 0x20, 0x00, 0x80, 0x01, 0xFF}),
              reader.commands.front().data);
    answer(0xB1, {1, 0, 6});
    EXPECT_THROW(commands->enterPIN(entry), LibLogicalAccessException);
}

TEST_F(OSDPTest, fileTransferWaitsForTheEnd)
{
    connect();
    ByteVector received;
    int idle       = 0;
    reader.handler = [&](const FakeReader::Command &c) {
        if (c.code == 0x62)
            return Reply{0x46, {10, 0x80, 0x00}}; // 128 bytes
        EXPECT_EQ(0x7C, c.code);
        const size_t length = c.data[9] | (c.data[10] << 8);
        EXPECT_EQ(11 + length, c.data.size());
        received.insert(received.end(), c.data.begin() + 11, c.data.end());
        uint8_t status = 0;
        if (received.size() == 300)
            status = length == 0 && ++idle == 2 ? 1 : 3;
        return Reply{0x7A, {0x01, 1, 0, status, 0, 0, 0}};
    };
    ByteVector file(300);
    for (size_t i = 0; i < file.size(); ++i)
        file[i] = static_cast<uint8_t>(i);
    EXPECT_EQ(FileTransferStatus::Processed, commands->fileTransfer(file).statusDetail);
    EXPECT_EQ(file, received);
    EXPECT_EQ(2, idle);
    for (const auto &packet : transport->sent)
        EXPECT_LE(packet.size(), 128u);
}

TEST_F(OSDPTest, fileTransferStopsOnError)
{
    connect();
    int fragments  = 0;
    reader.handler = [&](const FakeReader::Command &c) {
        if (c.code == 0x62)
            return Reply{0x41, {3}};
        ++fragments;
        return Reply{0x7A, {0x01, 0, 0, 0xFE, 0xFF, 0, 0}};
    };
    EXPECT_EQ(FileTransferStatus::UnrecognizedContent,
              commands->fileTransfer(ByteVector(500)).statusDetail);
    EXPECT_EQ(1, fragments);
}

TEST_F(OSDPTest, communicationSettingsReconnect)
{
    connect();
    reader.handler = [&](const FakeReader::Command &c) {
        return c.code == 0x6E ? Reply{0x54, {0x07, 0x00, 0xC2, 0x01, 0x00}} : Reply{0x40, {}};
    };
    unit->setCommunicationSettings(7, 115200);
    EXPECT_EQ(7, unit->getOSDPConfiguration()->getRS485Address());
    EXPECT_EQ(7, reader.address);
    EXPECT_GE(transport->disconnections, 1);
}

TEST(OSDPFrame, acceptsChecksumAndRejectsCorruption)
{
    OSDPChannel channel;
    ByteVector ack = {0x53, 0x80, 0x07, 0x00, 0x01, 0x40};
    uint8_t sum    = 0;
    for (uint8_t b : ack)
        sum = static_cast<uint8_t>(sum + b);
    ack.push_back(static_cast<uint8_t>(-sum));
    channel.unPackage(ack);
    EXPECT_EQ(OSDP_ACK, channel.getCommandsType());
    EXPECT_TRUE(channel.getData().empty());

    ack[5] = 0x41;
    EXPECT_THROW(channel.unPackage(ack), std::invalid_argument);
    EXPECT_THROW(channel.unPackage({0x53, 0x80, 0xFF, 0x00, 0x01, 0x40, 0x00}),
                 std::invalid_argument);
    EXPECT_THROW(channel.unPackage({}), std::invalid_argument);
}

TEST(OSDPFrame, bufferParserSkipsGarbage)
{
    OSDPBufferParser parser;
    boost::circular_buffer<unsigned char> buffer(256);
    const ByteVector ack = {0x53, 0x80, 0x07, 0x00, 0x01, 0x40, 0xE5};
    for (uint8_t b : concat({0xFF, 0x53, 0x00, 0x00, 0x00, 0x00}, ack))
        buffer.push_back(b);
    ByteVector result;
    for (int i = 0; i < 5 && result.empty(); ++i)
        result = parser.getValidBuffer(buffer);
    EXPECT_EQ(ack, result);
}
}

TEST_F(OSDPTest, eventsShorterThanTheyAnnounce)
{
    connect();
    int events = 0;
    commands->setCardEventHandler([&](uint8_t, const ByteVector &, uint16_t) { ++events; });
    commands->setKeypadEventHandler([&](uint8_t, const ByteVector &, uint16_t) { ++events; });

    answer(0x50, {0, 0, 32, 0, 1, 2, 3}); // 32 bits, 3 bytes
    commands->poll();
    answer(0x51, {0, 0, 4, 1, 2, 3}); // 4 characters, 3 bytes
    commands->poll();
    answer(0x53, {1, 3, '4', '2'}); // 3 digits, 2 bytes
    commands->poll();
    EXPECT_EQ(0, events);

    s_text_cmd text = {};
    text.length     = 0xFF;
    EXPECT_THROW(commands->text(text), std::invalid_argument);
}

TEST_F(OSDPTest, failedConnectionClosesThePort)
{
    answer(0x41, {0x03});
    reader.plainAnswers = true;
    silences            = 1000;
    EXPECT_ANY_THROW(unit->connectToReader());
    EXPECT_EQ(1, transport->disconnections);
}

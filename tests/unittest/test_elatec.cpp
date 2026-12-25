#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <string>

#include <boost/circular_buffer.hpp>
#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816commands.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimechip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarechip.hpp>
#include <logicalaccess/plugins/readers/elatec/elatecreaderunit.hpp>
#include <logicalaccess/plugins/readers/elatec/elatecreaderunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecapdudatatransport.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecbufferparser.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecsimpleprotocolreadercardadapter.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{
ByteVector parse(CircularBufferParser &parser, const ByteVector &received)
{
    boost::circular_buffer<unsigned char> buffer(256);
    buffer.insert(buffer.end(), received.begin(), received.end());
    return parser.getValidBuffer(buffer);
}

ByteVector hex(const std::string &text)
{
    return BufferHelper::fromHexString(text);
}

ByteVector ascii(const std::string &text)
{
    return ByteVector(text.begin(), text.end());
}

/// A TWN4 with the Simple Protocol, in ASCII: gives known answers to known commands.
struct FakeTWN4
{
    explicit FakeTWN4(std::map<std::string, std::string> known)
        : answers(std::move(known))
        , transport(std::make_shared<FakeDataTransport>([this](const ByteVector &frame) {
            // Without the carriage return
            const std::string command(frame.begin(), frame.end() - 1);
            commands.push_back(command);
            const auto answer = answers.find(command);
            return ascii(answer == answers.end() ? "01" : answer->second);
        }))
        , unit(std::make_shared<ElatecReaderUnit>())
    {
        unit->setDataTransport(transport);
        // Whatever the file of the plugin contains
        unit->getElatecConfiguration()->resetConfiguration();
        unit->setCardType(CHIP_UNKNOWN);
    }

    std::map<std::string, std::string> answers;
    std::vector<std::string> commands;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<ElatecReaderUnit> unit;
};

/// A reader that only sends identifiers.
struct FakeStandardTWN4 : public DataTransport
{
    std::string getTransportType() const override { return "Fake"; }
    bool connect() override { return true; }
    void disconnect() override {}
    bool isConnected() override { return true; }
    std::string getName() const override { return "Fake"; }
    void serialize(boost::property_tree::ptree &) override {}
    void unSerialize(boost::property_tree::ptree &) override {}
    std::string getDefaultXmlNodeName() const override { return "Fake"; }
    void send(const ByteVector &) override { sent = true; }
    ByteVector receive(long) override
    {
        if (lines.empty())
            return ByteVector();
        const auto line = lines.front();
        lines.erase(lines.begin());
        return ascii(line);
    }

    std::vector<std::string> lines;
    bool sent = false;
};

const std::string SEARCH = "050020";
}

// The frames of the TWN3 must never change.
TEST(test_elatec_twn3, command_frame)
{
    ElatecReaderCardAdapter adapter;
    ASSERT_EQ(ByteVector({0x04, 0xFF, 0x11, 0xEA}), adapter.adaptCommand({0x11}));
    ASSERT_EQ(ByteVector({0x06, 0xFF, 0x20, 0x01, 0x02, 0xDA}),
              adapter.adaptCommand({0x20, 0x01, 0x02}));
}

TEST(test_elatec_twn3, answer_frame)
{
    auto transport = std::make_shared<FakeDataTransport>([](const ByteVector &) {
        return ByteVector{0x0A, 0x01, 0x11, 0x00, 0x02, 0x04, 0xA1, 0xB2, 0xC3, 0xCC};
    });
    ElatecReaderCardAdapter adapter;
    adapter.setDataTransport(transport);

    ASSERT_EQ(ByteVector({0x02, 0x04, 0xA1, 0xB2, 0xC3}),
              adapter.sendCommand(0x11, ByteVector()));
    ASSERT_EQ(ByteVector({0x04, 0xFF, 0x11, 0xEA}), transport->sent.at(0));
}

TEST(test_elatec_twn3, no_card)
{
    ElatecReaderCardAdapter adapter;
    adapter.adaptCommand({0x11});
    ASSERT_TRUE(adapter.adaptAnswer({0x05, 0x01, 0x11, 0x01, 0x14}).empty());
}

TEST(test_elatec_twn3, bad_answers)
{
    ElatecReaderCardAdapter adapter;
    adapter.adaptCommand({0x11});
    ASSERT_THROW(adapter.adaptAnswer({}), std::invalid_argument);
    ASSERT_THROW(adapter.adaptAnswer({0x05, 0x01, 0x11, 0x01, 0x15}),
                 std::invalid_argument); // Checksum
    ASSERT_THROW(adapter.adaptAnswer({0x05, 0x01, 0x12, 0x01, 0x17}),
                 std::invalid_argument); // Another command
}

TEST(test_elatec_twn3, parser)
{
    ElatecBufferParser parser;
    const ByteVector frame = {0x05, 0x01, 0x11, 0x01, 0x14};
    ASSERT_EQ(frame, parse(parser, frame));
    ASSERT_TRUE(parse(parser, {0x06, 0x01, 0x11, 0x01, 0x14}).empty());
}

TEST(test_elatec_twn3, reader_unit)
{
    bool present   = true;
    auto transport = std::make_shared<FakeDataTransport>([&](const ByteVector &) {
        return present ? hex("0A0111000204A1B2C3CC") : hex("0501110114");
    });
    auto unit = std::make_shared<ElatecReaderUnit>();
    unit->setDataTransport(transport);
    unit->setCardType(CHIP_UNKNOWN);
    unit->getElatecConfiguration()->setProtocol(EP_TWN3);

    ASSERT_EQ(ByteVector({0x11}), unit->getPingCommand());
    ASSERT_NE(nullptr, unit->getDefaultElatecReaderCardAdapter());
    ASSERT_EQ(nullptr, unit->getSimpleProtocolReaderCardAdapter());
    ASSERT_TRUE(unit->waitInsertion(1));
    ASSERT_EQ(hex("04A1B2C3"), unit->getSingleChip()->getChipIdentifier());
    ASSERT_EQ(hex("04FF11EA"), transport->sent.at(0));
    ASSERT_FALSE(unit->waitRemoval(1));
    present = false;
    ASSERT_TRUE(unit->waitRemoval(1));
    ASSERT_FALSE(unit->waitInsertion(1));
}

TEST(test_elatec_twn3, wait_forever)
{
    int polls      = 0;
    auto transport = std::make_shared<FakeDataTransport>([&](const ByteVector &) {
        return ++polls > 2 ? hex("0A0111000204A1B2C3CC") : hex("0501110114");
    });
    auto unit = std::make_shared<ElatecReaderUnit>();
    unit->setDataTransport(transport);
    unit->getElatecConfiguration()->setProtocol(EP_TWN3);
    ASSERT_TRUE(unit->waitInsertion(0));
    ASSERT_EQ(3, polls);
}

// The four formats, with the example of the Elatec manual (GetUSBType).
TEST(test_elatec_simple_protocol, formats)
{
    ElatecSimpleProtocolReaderCardAdapter text;
    ASSERT_EQ(ascii("0005\r"), text.adaptCommand(hex("0005")));
    ASSERT_EQ(hex("01"), text.adaptAnswer(ascii("0001")));

    ElatecSimpleProtocolReaderCardAdapter textCRC(false, true);
    ASSERT_EQ(ascii("000515A7\r"), textCRC.adaptCommand(hex("0005")));
    ASSERT_EQ(hex("01"), textCRC.adaptAnswer(ascii("000131E1")));
    ASSERT_THROW(textCRC.adaptAnswer(ascii("000131E2")), LibLogicalAccessException);
    ASSERT_THROW(textCRC.adaptAnswer(ascii("0001")), LibLogicalAccessException);

    ElatecSimpleProtocolReaderCardAdapter binary(true, false);
    ASSERT_EQ(hex("02000005"), binary.adaptCommand(hex("0005")));
    ASSERT_EQ(hex("01"), binary.adaptAnswer(hex("0001")));

    ElatecSimpleProtocolReaderCardAdapter binaryCRC(true, true);
    ASSERT_EQ(hex("0400000515A7"), binaryCRC.adaptCommand(hex("0005")));
    ASSERT_EQ(hex("01"), binaryCRC.adaptAnswer(hex("000131E1")));
}

TEST(test_elatec_simple_protocol, bad_answers)
{
    ElatecSimpleProtocolReaderCardAdapter adapter;
    for (const auto answer : {"", "01", "02", "05", "7F", "000", "0G", "Hello!"})
        ASSERT_THROW(adapter.adaptAnswer(ascii(answer)), LibLogicalAccessException);
    ASSERT_THROW(ElatecSimpleProtocolReaderCardAdapter::readArray(hex("0301")),
                 LibLogicalAccessException);
    ASSERT_THROW(ElatecSimpleProtocolReaderCardAdapter::readArray({}),
                 LibLogicalAccessException);
}

TEST(test_elatec_simple_protocol, text_parser)
{
    ElatecTextBufferParser parser;
    boost::circular_buffer<unsigned char> buffer(4096);
    const auto add = [&buffer](const std::string &text) {
        buffer.insert(buffer.end(), text.begin(), text.end());
    };
    add("00");
    ASSERT_TRUE(parser.getValidBuffer(buffer).empty());
    add("01\r\r0002");
    ASSERT_EQ(ascii("0001"), parser.getValidBuffer(buffer));
    ASSERT_TRUE(parser.getValidBuffer(buffer).empty());
    add("\r");
    ASSERT_EQ(ascii("0002"), parser.getValidBuffer(buffer));
    ASSERT_TRUE(buffer.empty());

    const std::string longest(520, 'A');
    add(longest + "\r");
    ASSERT_EQ(ascii(longest), parser.getValidBuffer(buffer));

    ElatecTextBufferParser lines("\r\n");
    ASSERT_TRUE(parse(lines, ascii("1234\r")).empty());
    ASSERT_EQ(ascii("1234"), parse(lines, ascii("1234\r\n")));
}

TEST(test_elatec_simple_protocol, binary_parser)
{
    ElatecBinaryBufferParser parser;
    ASSERT_TRUE(parse(parser, hex("02")).empty());
    ASSERT_TRUE(parse(parser, hex("020000")).empty());
    ASSERT_EQ(hex("0001"), parse(parser, hex("02000001")));
    ASSERT_EQ(hex("0001"), parse(parser, hex("000002000001")));
}

TEST(test_elatec_configuration, xml)
{
    ElatecReaderUnitConfiguration configuration;
    ASSERT_EQ(EP_TWN4_SIMPLE, configuration.getProtocol());

    configuration.setProtocol(EP_TWN4_STANDARD);
    configuration.setBinaryFrames(true);
    configuration.setUseCRC(true);
    configuration.setTagTypes(0x0007FE2F, 0xFFFFFFFF);
    configuration.setIdentifierFormat(EIF_DECIMAL);
    configuration.setPrefix("ID ");
    configuration.setSuffix("\r\n");
    configuration.setRemovalTimeout(500);
    boost::property_tree::ptree tree;
    configuration.serialize(tree);

    ElatecReaderUnitConfiguration copy;
    copy.unSerialize(tree.get_child(copy.getDefaultXmlNodeName()));
    ASSERT_EQ(EP_TWN4_STANDARD, copy.getProtocol());
    ASSERT_TRUE(copy.getBinaryFrames());
    ASSERT_TRUE(copy.getUseCRC());
    ASSERT_EQ(0x0007FE2Fu, copy.getLowFrequencyTagTypes());
    ASSERT_EQ(0xFFFFFFFFu, copy.getHighFrequencyTagTypes());
    ASSERT_EQ(EIF_DECIMAL, copy.getIdentifierFormat());
    ASSERT_EQ("ID ", copy.getPrefix());
    ASSERT_EQ("\r\n", copy.getSuffix());
    ASSERT_EQ(500u, copy.getRemovalTimeout());

    // A file of a previous version doesn't have these settings.
    boost::property_tree::ptree empty;
    copy.unSerialize(empty);
    ASSERT_EQ(EP_TWN4_STANDARD, copy.getProtocol());

    empty.put("Protocol", "TWN5");
    ASSERT_THROW(copy.unSerialize(empty), std::invalid_argument);
    ASSERT_THROW(copy.setSuffix(""), std::invalid_argument);
}

TEST(test_elatec_twn4, version)
{
    FakeTWN4 reader({{"0004FF", "001A" + BufferHelper::getHex(
                                             ascii("TWN4/B1.03/CCF1.57/PRS1.03"))}});
    ASSERT_EQ("TWN4/B1.03/CCF1.57/PRS1.03", reader.unit->getFirmwareVersion());
    ASSERT_EQ(hex("0004FF"), reader.unit->getPingCommand());
}

TEST(test_elatec_twn4, rf_off)
{
    FakeTWN4 reader({{"0501", "00"}});
    reader.unit->setRFOff();
    ASSERT_EQ(std::vector<std::string>({"0501"}), reader.commands);
}

TEST(test_elatec_twn4, identification)
{
    // The answer to SearchTag, the one to GetSAK, then the type of the card
    const std::vector<std::vector<std::string>> cards = {
        {"000180200466CF4DC2", "000108", "Mifare1K"},
        {"000180200466CF4DC2", "000118", "Mifare4K"},
        {"000180200466CF4DC2", "000109", "MifareMini"},
        {"0001803807046CF4DC2A3B80", "000100", "MifareUltralight"},
        {"000180200466CF4DC2", "000102", "GenericTag"},
        {"000180200466CF4DC2", "0000", "GenericTag"},
        {"0001401F0466CF4DC2", "", "EM4102"},
        {"0001491A0466CF4DC2", "", "Prox"},
        {"00014D1A0466CF4DC2", "", "Indala"},
        {"000153200466CF4DC2", "", "GenericTag"},
        {"000182200466CF4DC2", "", "ISO15693"},
        {"000183200466CF4DC2", "", "LegicPrime"},
        {"000185200466CF4DC2", "", "FeliCa"},
        {"000189200466CF4DC2", "", "Topaz"}};
    for (const auto &card : cards)
    {
        FakeTWN4 reader({{SEARCH, card[0]}, {"1205", card[1]}});
        const auto chip = reader.unit->getChipInAir();
        ASSERT_NE(nullptr, chip) << card[2];
        ASSERT_EQ(card[2], chip->getCardType());
        const auto identifier = chip->getChipIdentifier();
        ASSERT_EQ(card[0].substr(10), BufferHelper::getHex(identifier));
    }

    FakeTWN4 nothing({{SEARCH, "0000"}});
    ASSERT_EQ(nullptr, nothing.unit->getChipInAir());

    FakeTWN4 truncated({{SEARCH, "000180200466"}});
    ASSERT_THROW(truncated.unit->getChipInAir(), LibLogicalAccessException);
}

TEST(test_elatec_twn4, forced_type)
{
    FakeTWN4 reader({{SEARCH, "000183200466CF4DC2"}});
    reader.unit->setCardType("LegicAdvant");
    ASSERT_EQ("LegicAdvant", reader.unit->getChipInAir()->getCardType());
    ASSERT_EQ(1u, reader.commands.size());
}

TEST(test_elatec_twn4, tag_types)
{
    // The example of the Elatec manual: only MIFARE
    FakeTWN4 reader({{"05020000000001000000", "00"}, {SEARCH, "0000"}});
    reader.unit->getElatecConfiguration()->setTagTypes(0, 1);
    reader.unit->getChipInAir();
    reader.unit->getChipInAir();
    ASSERT_EQ(std::vector<std::string>({"05020000000001000000", SEARCH, SEARCH}),
              reader.commands);
}

TEST(test_elatec_twn4, desfire)
{
    const auto apdu = [](const std::string &command) {
        std::string length = BufferHelper::getHex(
            ByteVector{static_cast<unsigned char>(command.size() / 2)});
        return "1203" + length + command + "FF";
    };
    std::map<std::string, std::string> answers = {
        {SEARCH, "0001803807046CF4DC2A3B80"},
        {"1205", "000120"},
        {"120020", "000106067577810280"},
        {"1202", "0001"},
        {apdu("905A00000300000000"), "0001029100"},
        {apdu("9060000000"), "00010904010133001A0591AF"},
        {apdu("90AF000000"), "0001029100"}};
    // The version has three parts.
    FakeTWN4 reader(answers);
    int part         = 0;
    std::string major = "12";
    reader.transport = std::make_shared<FakeDataTransport>([&](const ByteVector &frame) {
        const std::string command(frame.begin(), frame.end() - 1);
        reader.commands.push_back(command);
        if (command == apdu("9060000000"))
        {
            part = 0;
            return ascii("00010904010133001A0591AF");
        }
        if (command == apdu("90AF000000"))
        {
            return ascii(part++ == 0 ? "0001090401010" + major.substr(1) + "001A0591AF"
                                     : "00011004010203040506BA5C12341234569100");
        }
        const auto answer = answers.find(command);
        return ascii(answer == answers.end() ? "01" : answer->second);
    });
    reader.unit->setDataTransport(reader.transport);

    for (const auto &version : {"1", "2", "3"})
    {
        major = std::string("1") + version;
        ASSERT_TRUE(reader.unit->waitInsertion(1));
        const auto chip = reader.unit->getSingleChip();
        ASSERT_EQ(std::string("DESFireEV") + version, chip->getCardType());
        ASSERT_EQ(hex("046CF4DC2A3B80"), chip->getChipIdentifier());
    }

    // The presence check doesn't select the card again.
    reader.commands.clear();
    ASSERT_FALSE(reader.unit->waitRemoval(1));
    ASSERT_EQ(std::vector<std::string>({"1202"}), reader.commands);
    answers["1202"] = "0000";
    answers[SEARCH] = "0000";
    ASSERT_TRUE(reader.unit->waitRemoval(1));
}

TEST(test_elatec_twn4, iso7816)
{
    // The card refuses the DESFire commands.
    FakeTWN4 reader({{SEARCH, "000180200408CF4DC2"},
                     {"1205", "000120"},
                     {"120020", "0001050578807002"},
                     {"120309905A00000300000000FF", "0001026E00"},
                     {"12030700A4040002112200FF", "0001029000"}});
    const auto chip = reader.unit->getChipInAir();
    ASSERT_EQ("ISO7816", chip->getCardType());
    ASSERT_NE(nullptr, std::dynamic_pointer_cast<ISO7816Commands>(chip->getCommands()));
    ASSERT_EQ(SEARCH, reader.commands.back());
}

TEST(test_elatec_twn4, apdu)
{
    // The example of the Elatec manual
    FakeTWN4 reader({{"1203016020FF", "01"}, {"12030160FF", "0001026F00"}});
    const auto adapter = reader.unit->getSimpleProtocolReaderCardAdapter();
    ElatecAPDUDataTransport transport(adapter);
    ASSERT_EQ(hex("6F00"), transport.sendCommand(hex("60"), 1234));
    ASSERT_EQ(1234, reader.transport->timeouts.back());
    ASSERT_THROW(transport.sendCommand(ByteVector(256, 0x00), 100),
                 std::invalid_argument);

    reader.answers["12030160FF"] = "0000";
    ASSERT_THROW(transport.sendCommand(hex("60"), 100), CardException);
}

TEST(test_elatec_twn4, mifare_classic)
{
    const std::string block = "00112233445566778899AABBCCDDEEFF";
    FakeTWN4 reader({{SEARCH, "000180200466CF4DC2"},
                     {"1205", "000118"},
                     {"0B00FFFFFFFFFFFF0001", "0001"},
                     {"0B00FFFFFFFFFFFF0121", "0001"},
                     {"0B00FFFFFFFFFFFF0002", "0000"},
                     {"0B0104", "0001" + block},
                     {"0B0105", "0000"},
                     {"0B0204" + block, "0001"},
                     {"0B050401020000", "0001"},
                     {"0B060401000000", "0001"},
                     {"0B070406", "0001"}});
    const auto chip     = reader.unit->getChipInAir();
    const auto commands = std::dynamic_pointer_cast<MifareCommands>(chip->getCommands());
    ASSERT_NE(nullptr, commands);
    ASSERT_THROW(commands->authenticate(4, 0, KT_KEY_A), LibLogicalAccessException);
    commands->loadKey(0, KT_KEY_A, std::make_shared<MifareKey>("ff ff ff ff ff ff"));

    commands->authenticate(4, 0, KT_KEY_A);
    commands->authenticate(144, 0, KT_KEY_B); // Sector 33: 16 blocks
    ASSERT_EQ(hex(block), commands->readBinary(4, 16));
    ASSERT_THROW(commands->readBinary(5, 16), CardException);
    commands->updateBinary(4, hex(block));
    ASSERT_THROW(commands->updateBinary(4, hex("00")), std::invalid_argument);
    commands->increment(4, 0x0201);
    commands->decrement(4, 1);
    commands->copyValueBlock(4, 6);

    // The card is selected again after a failure.
    ASSERT_THROW(commands->authenticate(8, 0, KT_KEY_A), CardException);
    ASSERT_EQ(SEARCH, reader.commands.back());
}

TEST(test_elatec_twn4, legic)
{
    // The example of the Elatec manual
    FakeTWN4 reader(
        {{SEARCH, "000183200466CF4DC2"},
         {"0901020A00FFB80B", "0001100F0A000009010501001801030100EB63"}});
    const auto chip =
        std::dynamic_pointer_cast<LegicPrimeChip>(reader.unit->getChipInAir());
    ASSERT_NE(nullptr, chip);
    const auto commands = chip->getLegicCommands();
    ASSERT_NE(nullptr, commands);
    ASSERT_EQ(hex("0F0A000009010501001801030100EB63"),
              commands->transceive(hex("0A00"), 3000));
    ASSERT_THROW(commands->listSegments(), CardException);
}

TEST(test_elatec_standard, identifiers)
{
    auto transport = std::make_shared<FakeStandardTWN4>();
    auto unit      = std::make_shared<ElatecReaderUnit>();
    unit->setDataTransport(transport);
    unit->setCardType(CHIP_UNKNOWN);
    const auto configuration = unit->getElatecConfiguration();
    configuration->resetConfiguration();
    configuration->setProtocol(EP_TWN4_STANDARD);

    ASSERT_TRUE(unit->getPingCommand().empty());
    transport->lines = {"0466CF4D"};
    ASSERT_EQ(hex("0466CF4D"), unit->getChipInAir()->getChipIdentifier());
    transport->lines = {"\n0466CF4D"};
    ASSERT_EQ(hex("0466CF4D"), unit->getChipInAir()->getChipIdentifier());
    transport->lines = {"Hello"};
    ASSERT_EQ(nullptr, unit->getChipInAir());

    configuration->setPrefix("ID:");
    configuration->setIdentifierFormat(EIF_DECIMAL);
    transport->lines = {"ID:0305419896"};
    ASSERT_EQ(hex("12345678"), unit->getChipInAir()->getChipIdentifier());
    configuration->setIdentifierFormat(EIF_BINARY);
    transport->lines = {"ID:0000000100000010"};
    ASSERT_EQ(hex("0102"), unit->getChipInAir()->getChipIdentifier());
    ASSERT_FALSE(transport->sent);
}

TEST(test_elatec_standard, removal)
{
    auto transport = std::make_shared<FakeStandardTWN4>();
    auto unit      = std::make_shared<ElatecReaderUnit>();
    unit->setDataTransport(transport);
    const auto configuration = unit->getElatecConfiguration();
    configuration->resetConfiguration();
    configuration->setProtocol(EP_TWN4_STANDARD);
    configuration->setRemovalTimeout(50);

    transport->lines = {"01020304", "01020304", "05060708"};
    ASSERT_TRUE(unit->waitInsertion(100));
    // Another card: the first one is removed, and the other one is not lost.
    ASSERT_TRUE(unit->waitRemoval(1000));
    ASSERT_TRUE(unit->waitInsertion(100));
    ASSERT_EQ(hex("05060708"), unit->getSingleChip()->getChipIdentifier());
    ASSERT_FALSE(unit->waitRemoval(1));
    ASSERT_TRUE(unit->waitRemoval(1000)); // Nothing received
    ASSERT_FALSE(unit->waitInsertion(10));
}

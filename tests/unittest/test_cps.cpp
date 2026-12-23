#include "fake_datatransport.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3chip.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3storagecardservice.hpp>
#include <logicalaccess/plugins/cards/cps3/cps4application.hpp>
#include <logicalaccess/plugins/cards/cps3/cpsdata.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816location.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/cps3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>

#include <boost/property_tree/ptree.hpp>

#include <map>

using namespace logicalaccess;

namespace
{
ByteVector hex(const std::string &s) { return BufferHelper::fromHexString(s); }

ByteVector ok(ByteVector data = {})
{
    data.insert(data.end(), {0x90, 0x00});
    return data;
}

bool startsWith(const ByteVector &data, const ByteVector &prefix)
{
    return data.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), data.begin());
}

ByteVector sequence(size_t length)
{
    ByteVector r(length);
    for (size_t i = 0; i < length; ++i)
        r[i] = static_cast<uint8_t>(i * 7);
    return r;
}

/// The samples of the ANS documents.
const ByteVector SERIAL_NUMBER = hex("5A0A8025000001030953290F");

/// A CPS3 chip, whose card has files by directory and identifier.
struct CPS3Card
{
    explicit CPS3Card(uint8_t controlTag = 0x62)
        : controlTag(controlTag)
        , transport(std::make_shared<FakeDataTransport>(
              [this](const ByteVector &apdu) { return answer(apdu); }))
        , chip(std::make_shared<CPS3Chip>())
        , commands(std::make_shared<CPS3ISO7816Commands>())
        , adapter(std::make_shared<ISO7816ReaderCardAdapter>())
    {
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);

        files[{0x3F00, 0xD003}] = SERIAL_NUMBER;
        files[{0x0001, 0xD107}] = sequence(4096);
    }

    ByteVector answer(const ByteVector &apdu)
    {
        const auto id = [&] { return static_cast<uint16_t>(apdu[5] << 8 | apdu[6]); };
        if (startsWith(apdu, {0x00, 0xA4, 0x00, 0x0C, 0x02}))
        {
            if (id() != 0x3F00 && id() != 0x0001)
                return {0x6A, 0x82};
            directory = id();
            return ok();
        }
        if (startsWith(apdu, {0x00, 0xA4, 0x02, 0x04, 0x02}))
        {
            const auto it = files.find({directory, id()});
            if (it == files.end())
                return {0x6A, 0x82};
            current          = it->second;
            const auto size  = current.size();
            ByteVector value = {0x80, 0x03, 0x00, uint8_t(size >> 8), uint8_t(size),
                                0x82, 0x01, 0x01};
            value.insert(value.begin(), {controlTag, uint8_t(value.size())});
            return ok(value);
        }
        if (startsWith(apdu, {0x00, 0xB0}) && apdu.size() == 5)
        {
            if (locked)
                return {0x69, 0x82};
            const size_t offset = apdu[2] << 8 | apdu[3];
            if (apdu[4] == 0 || apdu[4] > 0xE7 || offset + apdu[4] > current.size())
                return {0x67, 0x00};
            return ok(ByteVector(current.begin() + offset, current.begin() + offset + apdu[4]));
        }
        return {0x6D, 0x00};
    }

    uint8_t controlTag;
    bool locked = false;
    std::map<std::pair<uint16_t, uint16_t>, ByteVector> files;
    uint16_t directory = 0;
    ByteVector current;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<CPS3Chip> chip;
    std::shared_ptr<CPS3ISO7816Commands> commands;
    std::shared_ptr<ISO7816ReaderCardAdapter> adapter;
};

/// A CPS4 chip. As with the real card, DESFire only answers once its applet is selected.
struct CPS4Card
{
    CPS4Card()
        : transport(std::make_shared<FakeDataTransport>(
              [this](const ByteVector &apdu) { return answer(apdu); }))
        , chip(std::make_shared<DESFireEV3Chip>())
        , commands(std::make_shared<DESFireEV3ISO7816Commands>())
        , adapter(std::make_shared<ISO7816ReaderCardAdapter>())
    {
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<DESFireISO7816ResultChecker>());
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);

        files[1] = hex("8114333042303235363930352F4350455430303030310000000000000000000000");
        files[2] = hex("81053100603747");
        files[3] = SERIAL_NUMBER;
        files[4] = ByteVector(300);
        files[5] = sequence(300);
    }

    ByteVector answer(const ByteVector &apdu)
    {
        if (startsWith(apdu, hex("00A4040007D2760000850100")))
        {
            applet      = true;
            application = false;
            return ok();
        }
        if (!applet)
            return {0x6A, 0x82};
        if (startsWith(apdu, hex("00A4000002A000")))
        {
            application = present;
            return present ? ok() : ByteVector{0x6A, 0x82};
        }
        if (startsWith(apdu, hex("905A000003000000")))
        {
            application = false;
            return {0x91, 0x00};
        }
        if (application && startsWith(apdu, {0x00, 0xB0}) && apdu.size() == 5 &&
            (apdu[2] & 0xE0) == 0x80 && files.count(apdu[2] & 0x1F))
        {
            const int number = apdu[2] & 0x1F;
            if (number == locked)
                return {0x69, 0x82};
            const auto &file = files[number];
            if (size_t(apdu[3] + apdu[4]) > file.size())
                return {0x67, 0x00};
            return ok(ByteVector(file.begin() + apdu[3], file.begin() + apdu[3] + apdu[4]));
        }
        return {0x6D, 0x00};
    }

    bool present     = true;
    int locked       = 0;
    bool applet      = false;
    bool application = false;
    std::map<int, ByteVector> files;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<DESFireEV3Chip> chip;
    std::shared_ptr<DESFireEV3ISO7816Commands> commands;
    std::shared_ptr<ISO7816ReaderCardAdapter> adapter;
};
}

TEST(CPSData, serialNumber)
{
    EXPECT_EQ("8025000001030953290", parseCPSSerialNumber(SERIAL_NUMBER));
    EXPECT_THROW(parseCPSSerialNumber({}), LibLogicalAccessException);
    EXPECT_THROW(parseCPSSerialNumber(ByteVector(12)), LibLogicalAccessException);
    EXPECT_THROW(parseCPSSerialNumber(hex("5A0A80250000010309532900")), LibLogicalAccessException);
    EXPECT_THROW(parseCPSSerialNumber(hex("5A0A802500000103095A290F")), LibLogicalAccessException);
}

TEST(CPS3, readsSerialNumber)
{
    for (const uint8_t tag : {0x62, 0x6F})
    {
        CPS3Card card(tag);
        ASSERT_TRUE(card.chip->getCPS3Commands());
        ASSERT_TRUE(card.chip->getISO7816Commands());
        EXPECT_EQ("8025000001030953290", card.chip->getCPS3Commands()->getSerialNumber());
    }
}

TEST(CPS3, readsLongFileAndRanges)
{
    CPS3Card card;
    const auto data = sequence(4096);
    EXPECT_EQ(data, card.commands->readFile(CPS3_DF_CPS, CPS3_EF_DATA));
    EXPECT_EQ(ByteVector(data.begin() + 300, data.begin() + 800),
              card.commands->readFile(CPS3_DF_CPS, CPS3_EF_DATA, 300, 500));
    EXPECT_THROW(card.commands->readFile(CPS3_DF_CPS, CPS3_EF_DATA, 4000, 97),
                 std::invalid_argument);
    EXPECT_THROW(card.commands->readFile(CPS3_DF_CPS, CPS3_EF_DATA, 4097), std::invalid_argument);
}

TEST(CPS3, reportsCardErrors)
{
    CPS3Card card;
    EXPECT_THROW(card.commands->readFile(CPS3_DF_MASTER, 0x1234), CardException);
    card.locked = true;
    EXPECT_THROW(card.commands->getSerialNumber(), CardException);
}

TEST(CPS3, storageService)
{
    CPS3Card card;
    const auto storage =
        std::dynamic_pointer_cast<StorageCardService>(card.chip->getService(CST_STORAGE));
    ASSERT_TRUE(storage);

    const auto nodes = card.chip->getRootLocationNode()->getChildrens();
    ASSERT_EQ(2u, nodes.size());
    EXPECT_EQ(SERIAL_NUMBER, storage->readData(nodes[0]->getLocation(), nullptr, 0, CB_DEFAULT));
    EXPECT_EQ(nodes[1]->getLength(),
              storage->readData(nodes[1]->getLocation(), nullptr, 0, CB_DEFAULT).size());

    // Not an empty success anymore.
    EXPECT_THROW(storage->readData(std::make_shared<CPS3Location>(), nullptr, 0, CB_DEFAULT),
                 std::invalid_argument);
}

TEST(CPS3, locationXml)
{
    CPS3Location location;
    EXPECT_EQ("CPS3", location.getCardType());
    location.directory = CPS3_DF_CPS;
    location.fileid    = CPS3_EF_DATA;
    boost::property_tree::ptree tree;
    location.serialize(tree);

    CPS3Location loaded;
    EXPECT_FALSE(loaded == location);
    loaded.unSerialize(tree.get_child("CPS3Location"));
    EXPECT_TRUE(loaded == location);

    boost::property_tree::ptree empty;
    loaded.unSerialize(empty);
    EXPECT_TRUE(loaded == CPS3Location());
}

TEST(ISO7816, locationKeepsItsName)
{
    for (const auto &name : {hex("E828BD080F8025000001FF0010"), ByteVector(16, 0xA5),
                             hex("A000"), ByteVector()})
    {
        ISO7816Location location;
        std::copy(name.begin(), name.end(), location.dfname);
        location.dfnamelen = static_cast<int>(name.size());
        location.fileid    = 0xD003;
        location.fileType  = IFT_TRANSPARENT;
        boost::property_tree::ptree tree;
        location.serialize(tree);

        // Nothing must be left from a previous name.
        ISO7816Location loaded;
        std::fill_n(loaded.dfname, 16, static_cast<unsigned char>(0xFF));
        loaded.dfnamelen = 16;
        loaded.unSerialize(tree.get_child("ISO7816Location"));
        EXPECT_TRUE(loaded == location) << name.size();
    }

    // Without name, as saved by the previous versions
    boost::property_tree::ptree tree;
    ISO7816Location().serialize(tree);
    tree.put("ISO7816Location.DFName", "00000000");
    ISO7816Location loaded;
    loaded.unSerialize(tree.get_child("ISO7816Location"));
    EXPECT_TRUE(loaded == ISO7816Location());

    ISO7816Location bad;
    bad.dfnamelen = 17;
    EXPECT_THROW(bad.serialize(tree), std::invalid_argument);
}

TEST(ISO7816, shortFileIdentifierHasFiveBits)
{
    CPS3Card card;
    EXPECT_THROW(card.commands->readBinary(1, 0, 0x1D), CardException);
    EXPECT_EQ(hex("00B09D0001"), card.transport->sent.back());
}

TEST(CPS4, readsIdentifiers)
{
    CPS4Card card;
    CPS4Application application(card.chip);
    EXPECT_TRUE(application.isPresent());
    EXPECT_EQ("8025000001030953290", application.getSerialNumber());
    EXPECT_EQ("3100603747", application.getCardIdentifier());
    EXPECT_EQ("30B0256905/CPET00001", application.getNationalIdentifier());
    EXPECT_EQ(sequence(300), application.readFile(CPS4_FILE_DATA));
    EXPECT_FALSE(card.application);
}

TEST(CPS4, readsIdentifiersWithoutTag)
{
    CPS4Card card;
    card.files[1] = hex("383939373030363232323837000000000000000000000000000000000000000000");
    card.files[2] = hex("31006409310000");
    CPS4Application application(card.chip);
    EXPECT_EQ("3100640931", application.getCardIdentifier());
    EXPECT_EQ("899700622287", application.getNationalIdentifier());
}

TEST(CPS4, otherDESFireCard)
{
    CPS4Card card;
    card.present = false;
    CPS4Application application(card.chip);
    EXPECT_FALSE(application.isPresent());
    EXPECT_THROW(application.getSerialNumber(), CardException);
}

TEST(CPS4, protectedIdentifier)
{
    CPS4Card card;
    card.locked = CPS4_FILE_NATIONAL_ID;
    CPS4Application application(card.chip);
    EXPECT_THROW(application.getNationalIdentifier(), CardException);
    EXPECT_FALSE(card.application);
    EXPECT_EQ("3100603747", application.getCardIdentifier());
}

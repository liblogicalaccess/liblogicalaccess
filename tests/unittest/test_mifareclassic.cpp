#include <gtest/gtest.h>

#include <map>
#include <memory>

#include <boost/dll/shared_library.hpp>
#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/dynlibrary/idynlibrary.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare1kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare4kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarecommands.hpp>
#include <logicalaccess/plugins/cards/mifare/mifareminichip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarelocation.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarenfctagcardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/pcsc/atrparser.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifare_acr1222L_commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifarespringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;


namespace
{

/// A card in memory. It accepts every key.
class FakeMifareCommands : public MifareCommands
{
  public:
    ByteVector readBinary(unsigned char blockno, size_t len) override
    {
        ByteVector block = memory[blockno];
        block.resize(len, 0x00);
        return block;
    }

    void updateBinary(unsigned char blockno, const ByteVector &buf) override
    {
        memory[blockno] = buf;
    }

    bool loadKey(unsigned char, MifareKeyType, std::shared_ptr<MifareKey>, bool) override
    {
        return true;
    }

    void loadKey(std::shared_ptr<Location>, MifareKeyType,
                 std::shared_ptr<MifareKey>) override
    {
    }

    void authenticate(unsigned char, unsigned char, MifareKeyType) override {}

    void authenticate(unsigned char, std::shared_ptr<KeyStorage>, MifareKeyType) override
    {
    }

    void increment(uint8_t, uint32_t) override {}

    void decrement(uint8_t, uint32_t) override {}

    std::map<int, ByteVector> memory;
};

MifareAccessInfo::SectorAccessBits bits(int dataCondition, int trailerCondition)
{
    MifareAccessInfo::SectorAccessBits sab;
    for (auto &data : sab.d_data_blocks_access_bits)
    {
        data.c1 = (dataCondition & 4) != 0;
        data.c2 = (dataCondition & 2) != 0;
        data.c3 = (dataCondition & 1) != 0;
    }
    sab.d_sector_trailer_access_bits.c1 = (trailerCondition & 4) != 0;
    sab.d_sector_trailer_access_bits.c2 = (trailerCondition & 2) != 0;
    sab.d_sector_trailer_access_bits.c3 = (trailerCondition & 1) != 0;
    return sab;
}

} // namespace

TEST(MifareClassic, ThePluginListsA4KChip)
{
    // Every plugin has a function with this name.
    const boost::dll::shared_library plugin(
        MIFARECARDS_LIBRARY, boost::dll::load_mode::search_system_folders);
    const auto getChipInfoAt =
        &plugin.get<bool(unsigned int, char *, size_t, void **)>("getChipInfoAt");

    char name[PLUGINOBJECT_MAXLEN] = {};
    void *getter                   = nullptr;
    ASSERT_TRUE(getChipInfoAt(1, name, sizeof(name), &getter));
    EXPECT_STREQ("Mifare4K", name);
    std::shared_ptr<Chip> chip;
    reinterpret_cast<getcard>(getter)(&chip);
    ASSERT_TRUE(chip);
    EXPECT_EQ("Mifare4K", chip->getCardType());
}

TEST(MifareClassic, ThePluginCreatesA4KChip)
{
    auto chip = std::dynamic_pointer_cast<MifareChip>(
        LibraryManager::getInstance()->getCard("Mifare4K"));
    ASSERT_TRUE(chip);
    EXPECT_EQ("Mifare4K", chip->getCardType());
    EXPECT_EQ(40u, chip->getNbSectors());
}

TEST(MifareClassic, KeyToWriteDataBlocks)
{
    // MF1S50yyX, access conditions for data blocks. Conditions that never allow to write
    // are left out.
    for (const int sector : {1, 33})
    {
        EXPECT_EQ(KT_KEY_A, MifareCommands::getKeyType(bits(0, 1), sector, 0, true));
        for (const int condition : {3, 4, 6})
            EXPECT_EQ(KT_KEY_B,
                      MifareCommands::getKeyType(bits(condition, 1), sector, 0, true))
                << "condition " << condition << " sector " << sector;
        EXPECT_EQ(KT_KEY_A, MifareCommands::getKeyType(bits(6, 1), sector, 0, false));
    }
}

TEST(MifareClassic, KeyToWriteTheTrailer)
{
    for (const int sector : {1, 33})
    {
        // The data condition differs, so that taking one for the other is noticed.
        const int trailer = MifareCommands::getNbBlocks(sector);
        for (const int condition : {0, 1})
            EXPECT_EQ(KT_KEY_A, MifareCommands::getKeyType(bits(4, condition), sector,
                                                           trailer, true))
                << "condition " << condition << " sector " << sector;
        for (const int condition : {3, 4, 5})
            EXPECT_EQ(KT_KEY_B, MifareCommands::getKeyType(bits(0, condition), sector,
                                                           trailer, true))
                << "condition " << condition << " sector " << sector;
        EXPECT_EQ(KT_KEY_A,
                  MifareCommands::getKeyType(bits(3, 1), sector, trailer, false));
    }
}

TEST(MifareClassic, MadEntriesAreFoundWhereTheyWereWritten)
{
    auto chip     = std::make_shared<Mifare4KChip>();
    auto commands = std::make_shared<FakeMifareCommands>();
    commands->setChip(chip);
    auto key = std::make_shared<MifareKey>("ff ff ff ff ff ff");
    // Valid empty directories.
    for (const int block : {1, 64})
    {
        const size_t size  = block == 1 ? 32 : 48;
        const ByteVector empty(size, 0x00);
        commands->memory[block].assign(16, 0x00);
        commands->memory[block][0] = MifareCommands::calculateMADCrc(empty.data(), size);
    }

    commands->setSectorToMAD(0x4857, 5, key, std::make_shared<MifareKey>());
    commands->setSectorToMAD(0x4858, 20, key, std::make_shared<MifareKey>());

    // AN10787: the application code comes first, then the function cluster code.
    EXPECT_EQ(0x57, commands->memory[1][10]);
    EXPECT_EQ(0x48, commands->memory[1][11]);
    EXPECT_EQ(0x58, commands->memory[64][8]);
    EXPECT_EQ(0x48, commands->memory[64][9]);
    EXPECT_EQ(5u, commands->getSectorFromMAD(0x4857, key));
    EXPECT_EQ(20u, commands->getSectorFromMAD(0x4858, key));
}

TEST(MifareClassic, MadSearchStaysInsideTheBuffer)
{
    // The identifier is behind the 32 bytes of the directory.
    ByteVector buffer(64, 0x00);
    buffer[40] = 0x57;
    buffer[41] = 0x48;
    EXPECT_EQ(static_cast<unsigned int>(-1),
              MifareCommands::findReferencedSector(0x4857, buffer.data(), 32));
    // The last entry is still found.
    buffer[30] = 0x57;
    buffer[31] = 0x48;
    EXPECT_EQ(15u, MifareCommands::findReferencedSector(0x4857, buffer.data(), 32));
}

namespace
{
/// A card with a valid empty directory.
template <typename ChipType>
struct Card
{
    Card()
        : chip(std::make_shared<ChipType>())
        , commands(std::make_shared<FakeMifareCommands>())
    {
        commands->setChip(chip);
        chip->setCommands(commands);
        for (int block = 0; block < 256; ++block)
            commands->memory[block].assign(16, 0x00);
        updateCrc(1, 32);
        updateCrc(64, 48);
    }

    ByteVector directory(int block, size_t size) const
    {
        ByteVector mad;
        for (; mad.size() < size; ++block)
            mad.insert(mad.end(), commands->memory[block].begin(),
                       commands->memory[block].end());
        return mad;
    }

    void updateCrc(int block, size_t size)
    {
        commands->memory[block][0] =
            MifareCommands::calculateMADCrc(directory(block, size).data(), size);
    }

    bool hasValidMad() const
    {
        const ByteVector mad = directory(1, 32);
        return MifareCommands::calculateMADCrc(mad.data(), mad.size()) == mad[0];
    }

    std::shared_ptr<StorageCardService> storage() const
    {
        return std::dynamic_pointer_cast<StorageCardService>(
            chip->getService(CST_STORAGE));
    }

    std::shared_ptr<MifareNFCTagCardService> nfc() const
    {
        return std::dynamic_pointer_cast<MifareNFCTagCardService>(
            chip->getService(CST_NFC_TAG));
    }

    std::shared_ptr<ChipType> chip;
    std::shared_ptr<FakeMifareCommands> commands;
};

std::shared_ptr<MifareLocation> madLocation(int sector, unsigned short aid)
{
    auto location    = std::make_shared<MifareLocation>();
    location->sector = sector;
    location->block  = 0;
    location->byte_  = 0;
    location->useMAD = true;
    location->aid    = aid;
    return location;
}

std::shared_ptr<NdefMessage> textMessage(size_t length)
{
    auto message = std::make_shared<NdefMessage>();
    message->addTextRecord(std::string(length, 'a'), "en");
    return message;
}

const std::shared_ptr<MifareKey> KEY   = std::make_shared<MifareKey>("ff ff ff ff ff ff");
const std::shared_ptr<MifareKey> NOKEY = std::make_shared<MifareKey>();
}

TEST(MifareClassic, KeyToReadDataBlocks)
{
    // MF1S50yyX, table 8. Condition 7 never allows to read.
    for (const int sector : {1, 33})
    {
        for (const int condition : {0, 1, 2, 4, 6})
            EXPECT_EQ(KT_KEY_A,
                      MifareCommands::getKeyType(bits(condition, 1), sector, 0, false))
                << "condition " << condition << " sector " << sector;
        for (const int condition : {3, 5})
            EXPECT_EQ(KT_KEY_B,
                      MifareCommands::getKeyType(bits(condition, 1), sector, 0, false))
                << "condition " << condition << " sector " << sector;
    }
}

TEST(MifareClassic, MadCrcMatchesTheExampleOfTheSpecification)
{
    // AN10787, table 11.
    const ByteVector mad = {0x89, 0x01, 0x01, 0x08, 0x01, 0x08, 0x01, 0x08,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
                            0x03, 0x10, 0x03, 0x10, 0x02, 0x10, 0x02, 0x10,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x30};
    EXPECT_EQ(mad[0], MifareCommands::calculateMADCrc(mad.data(), mad.size()));
}

TEST(MifareClassic, MadInfoByteIsABinarySectorNumber)
{
    // AN10787, 2.3 and 3.8. 10h must not be used.
    for (const int sector : {5, 10, 15})
    {
        Card<Mifare1KChip> card;
        card.commands->setSectorToMAD(0x4857, sector, KEY, NOKEY);
        EXPECT_EQ(sector, card.commands->memory[1][1]);
        EXPECT_TRUE(card.hasValidMad());
    }
}

TEST(MifareClassic, MadRefusesSectorsTheCardDoesNotHave)
{
    Card<Mifare1KChip> small1K;
    Card<Mifare4KChip> big;
    const auto memory1K = small1K.commands->memory, memory4K = big.commands->memory;
    EXPECT_ANY_THROW(small1K.commands->setSectorToMAD(0x4857, 0, KEY, NOKEY));
    EXPECT_ANY_THROW(small1K.commands->setSectorToMAD(0x4857, 17, KEY, NOKEY));
    EXPECT_ANY_THROW(big.commands->setSectorToMAD(0x4857, 16, KEY, NOKEY));
    EXPECT_ANY_THROW(big.commands->setSectorToMAD(0x4857, 40, KEY, NOKEY));
    EXPECT_EQ(memory1K, small1K.commands->memory);
    EXPECT_EQ(memory4K, big.commands->memory);
    EXPECT_NO_THROW(big.commands->setSectorToMAD(0x4857, 39, KEY, NOKEY));
    EXPECT_EQ(39u, big.commands->getSectorFromMAD(0x4857, KEY));
}

TEST(MifareClassic, UnknownApplicationIsNotWrittenOverTheMad)
{
    Card<Mifare1KChip> card;
    const auto before = card.commands->memory;
    EXPECT_THROW(card.storage()->writeData(madLocation(0, 0x4857), nullptr, nullptr,
                                           ByteVector(48, 0x55), CB_DEFAULT),
                 CardException);
    EXPECT_EQ(before, card.commands->memory);
    EXPECT_THROW(
        card.storage()->readData(madLocation(0, 0x4857), nullptr, 48, CB_DEFAULT),
        CardException);
}

TEST(MifareClassic, NdefKeepsAValidMad)
{
    Card<Mifare1KChip> card;
    // An information byte and the trailer content are not zeros on a real card.
    card.commands->memory[1][1] = 0x05;
    card.updateCrc(1, 32);
    card.commands->memory[3].assign(16, 0xFF);

    card.nfc()->writeNDEF(textMessage(60));
    EXPECT_TRUE(card.hasValidMad());
    EXPECT_EQ((ByteVector{0x03, 0xE1, 0x03, 0xE1, 0x00, 0x00}),
              ByteVector(card.commands->memory[1].begin() + 4,
                         card.commands->memory[1].begin() + 10));

    card.nfc()->eraseNDEF();
    EXPECT_TRUE(card.hasValidMad());
    EXPECT_EQ(0x00, card.commands->memory[1][4]);
}

TEST(MifareClassic, NdefThatDoesNotFitIsRefused)
{
    Card<Mifare1KChip> card;
    const auto before = card.commands->memory;
    // Sectors 2 to 15 have 672 bytes.
    EXPECT_THROW(card.nfc()->writeNDEF(textMessage(700)), CardException);
    EXPECT_EQ(before, card.commands->memory);
}

TEST(MifareClassic, NoNdefMessage)
{
    Card<Mifare1KChip> card;
    // The card isn't formatted for NDEF.
    EXPECT_FALSE(card.nfc()->readNDEF());
}

TEST(MifareClassic, AccessInfoEquality)
{
    MifareAccessInfo original, copy;
    original.generateInfos();
    original.gpb = 0x40;
    EXPECT_FALSE(copy == original);

    boost::property_tree::ptree tree;
    original.serialize(tree);
    copy.unSerialize(tree.get_child(original.getDefaultXmlNodeName()));
    EXPECT_TRUE(copy == original);

    copy.sab.setTransportConfiguration();
    EXPECT_FALSE(copy == original);
}

TEST(MifareClassic, EraseOnlyRemovesOneApplicationFromTheMad)
{
    // By sector, then by application identifier.
    for (const int sector : {5, 0})
    {
        Card<Mifare1KChip> card;
        auto &memory = card.commands->memory;
        card.commands->setSectorToMAD(0x4857, 5, KEY, NOKEY);
        card.commands->setSectorToMAD(0x4858, 6, KEY, NOKEY);
        memory[1][1] = 0x06; // Card publisher
        card.updateCrc(1, 32);
        const ByteVector madTrailer(16, 0xA5);
        memory[3] = madTrailer;
        memory[20].assign(16, 0x55);
        memory[24].assign(16, 0x66);

        card.storage()->erase(madLocation(sector, 0x4857), nullptr);

        EXPECT_EQ(ByteVector(16, 0x00), memory[20]);
        EXPECT_EQ(ByteVector(16, 0x66), memory[24]);
        EXPECT_TRUE(card.hasValidMad());
        EXPECT_EQ(static_cast<unsigned int>(-1),
                  card.commands->getSectorFromMAD(0x4857, KEY));
        EXPECT_EQ(6u, card.commands->getSectorFromMAD(0x4858, KEY));
        EXPECT_EQ(0x06, memory[1][1]);
        // The keys of the MAD are kept.
        EXPECT_EQ(madTrailer, memory[3]);
    }
}

TEST(MifareClassic, EraseOfAnUnknownApplicationChangesNothing)
{
    Card<Mifare1KChip> card;
    card.commands->setSectorToMAD(0x4858, 6, KEY, NOKEY);
    const auto before = card.commands->memory;
    EXPECT_THROW(card.storage()->erase(madLocation(0, 0x4857), nullptr), CardException);
    EXPECT_EQ(before, card.commands->memory);
}

TEST(MifareClassic, ErasedPublisherSectorIsNotReferencedAnymore)
{
    Card<Mifare4KChip> card;
    card.commands->setSectorToMAD(0x4857, 5, KEY, NOKEY);
    ASSERT_EQ(0x05, card.commands->memory[1][1]);
    card.storage()->erase(madLocation(5, 0x4857), nullptr);
    EXPECT_EQ(0x00, card.commands->memory[1][1]);
    EXPECT_TRUE(card.hasValidMad());

    // MAD2
    card.commands->setSectorToMAD(0x4858, 20, KEY, NOKEY);
    card.commands->setSectorToMAD(0x4859, 21, KEY, NOKEY);
    card.storage()->erase(madLocation(20, 0x4858), nullptr);
    EXPECT_EQ(21u, card.commands->getSectorFromMAD(0x4859, KEY));
    EXPECT_EQ(static_cast<unsigned int>(-1),
              card.commands->getSectorFromMAD(0x4858, KEY));
}

TEST(MifareClassic, CopyValueBlock)
{
    // Without the commands of the card: read, then write.
    Card<Mifare1KChip> card;
    card.commands->writeValueBlock(5, -42, 9);
    card.commands->copyValueBlock(5, 6);
    EXPECT_EQ(card.commands->memory[5], card.commands->memory[6]);

    const auto before = card.commands->memory;
    EXPECT_THROW(card.commands->copyValueBlock(4, 6), CardException); // Not a value
    EXPECT_THROW(card.commands->copyValueBlock(5, 8), std::invalid_argument);
    EXPECT_THROW(card.commands->copyValueBlock(5, 7), std::invalid_argument);
    EXPECT_THROW(card.commands->copyValueBlock(7, 5), std::invalid_argument);
    EXPECT_THROW(card.commands->copyValueBlock(1, 0), std::invalid_argument);
    EXPECT_EQ(before, card.commands->memory);

    // The sectors of 16 blocks of a 4K card
    card.commands->writeValueBlock(128, 1000, 0);
    card.commands->copyValueBlock(128, 142);
    EXPECT_EQ(card.commands->memory[128], card.commands->memory[142]);
    EXPECT_THROW(card.commands->copyValueBlock(128, 143), std::invalid_argument);
    EXPECT_THROW(card.commands->copyValueBlock(128, 144), std::invalid_argument);
}

namespace
{
template <typename Commands>
struct Reader
{
    Reader()
        : transport(std::make_shared<FakeDataTransport>(
              [](const ByteVector &) { return ByteVector{0x90, 0x00}; }))
    {
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands.setReaderCardAdapter(adapter);
    }

    std::shared_ptr<FakeDataTransport> transport;
    Commands commands;
};
}

TEST(MifareClassic, ValueBlocksOnSpringCard)
{
    // MIFARE CLASSIC VALUE instruction: the most significant byte of the operand is first.
    Reader<MifareSpringCardCommands> reader;
    const auto &sent = reader.transport->sent;
    reader.commands.increment(5, 0x01020304);
    EXPECT_EQ((ByteVector{0xFF, 0xF5, 0xC1, 5, 5, 0x01, 0x02, 0x03, 0x04, 5}), sent.back());
    reader.commands.decrement(5, 1);
    EXPECT_EQ((ByteVector{0xFF, 0xF5, 0xC0, 5, 5, 0x00, 0x00, 0x00, 0x01, 5}), sent.back());
    reader.commands.copyValueBlock(5, 6);
    EXPECT_EQ((ByteVector{0xFF, 0xF5, 0xC2, 5, 5, 0x00, 0x00, 0x00, 0x00, 6}), sent.back());
    EXPECT_THROW(reader.commands.copyValueBlock(5, 7), std::invalid_argument);
    EXPECT_EQ(3u, sent.size());
}

TEST(MifareClassic, ValueBlocksOnACS)
{
    // Example 3 of the ACR122U manual, "Restore Value Block"
    Reader<MifareACR1222LCommands> reader;
    reader.commands.copyValueBlock(5, 6);
    EXPECT_EQ((ByteVector{0xFF, 0xD7, 0x00, 0x05, 0x02, 0x03, 0x06}),
              reader.transport->sent.back());
    EXPECT_THROW(reader.commands.copyValueBlock(5, 9), std::invalid_argument);
    EXPECT_EQ(1u, reader.transport->sent.size());
}

TEST(MifareMini, IsCreatedFromItsATR)
{
    const std::string type =
        ATRParser::guessCardType("3B8F8001804F0CA000000306030026000000004D");
    EXPECT_EQ("MifareMini", type);
    EXPECT_EQ("MifareMini", ATRParser::guessCardType("3BF59100FF918171FE400041090000000C"));

    auto chip = std::dynamic_pointer_cast<MifareChip>(
        std::make_shared<PCSCReaderUnit>("Test")->createChip(type));
    ASSERT_TRUE(chip);
    EXPECT_EQ("MifareMini", chip->getCardType());
    EXPECT_EQ("Mifare", chip->getGenericCardType());
    EXPECT_TRUE(chip->getMifareCommands());
    EXPECT_EQ(5u, chip->getNbSectors());
    EXPECT_EQ(5u, chip->getRootLocationNode()->getChildrens().size());
}

TEST(MifareMini, DirectoryAndNdefStayInTheCard)
{
    Card<MifareMiniChip> card;
    EXPECT_THROW(card.commands->setSectorToMAD(0x4857, 5, KEY, NOKEY), std::invalid_argument);
    card.commands->setSectorToMAD(0x4857, 1, KEY, NOKEY);
    EXPECT_EQ(1u, card.commands->getSectorFromMAD(0x4857, KEY));

    // Sectors 2 to 4: 144 bytes, with 10 bytes around the text
    const auto before = card.commands->memory;
    EXPECT_THROW(card.nfc()->writeNDEF(textMessage(135)), CardException);
    EXPECT_EQ(before, card.commands->memory);

    card.nfc()->writeNDEF(textMessage(134));
    EXPECT_TRUE(card.hasValidMad());
    const ByteVector mad = card.directory(1, 32);
    for (int sector = 2; sector < 5; ++sector)
        EXPECT_EQ((ByteVector{0x03, 0xE1}),
                  ByteVector(mad.begin() + sector * 2, mad.begin() + sector * 2 + 2));
    for (int sector = 5; sector < 16; ++sector)
        EXPECT_EQ((ByteVector{0x05, 0x00}),
                  ByteVector(mad.begin() + sector * 2, mad.begin() + sector * 2 + 2));
    for (int block = 20; block < 64; ++block)
        EXPECT_EQ(before.at(block), card.commands->memory[block]) << block;
}

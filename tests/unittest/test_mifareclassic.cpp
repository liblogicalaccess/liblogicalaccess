#include <gtest/gtest.h>

#include <map>
#include <memory>

#include <boost/dll/shared_library.hpp>

#include <logicalaccess/dynlibrary/idynlibrary.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare4kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarecommands.hpp>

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

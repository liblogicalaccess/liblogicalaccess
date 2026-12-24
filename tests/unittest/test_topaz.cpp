/**
 * Topaz cards (NFC Forum Type 1 Tag) on simulated PC/SC readers.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/topaz/nfctag1cardservice.hpp>
#include <logicalaccess/plugins/cards/topaz/topazaccessinfo.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>
#include <logicalaccess/plugins/cards/topaz/topazstoragecardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazomnikeyxx27commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazpcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazscmcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazspringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/springcardreaderunit.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/nfctag/ndefrecord.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{
const size_t TOPAZ96  = 15 * 8;
const size_t TOPAZ512 = 64 * 8;

/// The memory of a card. The pages after 14 need the commands of the Topaz 512.
struct Memory
{
    explicit Memory(size_t size)
        : bytes(size, 0x00)
    {
        std::fill(bytes.begin(), bytes.begin() + 8, 0x25);
        bytes[112] = 0x01; // Pages 0, 13 and 14 are locked in the factory.
        bytes[113] = 0x60;
    }

    unsigned char hr0() const { return bytes.size() == TOPAZ96 ? 0x11 : 0x12; }

    ByteVector read(size_t address, size_t length) const
    {
        if (address + length > bytes.size())
            return {};
        return {bytes.begin() + address, bytes.begin() + address + length};
    }

    ByteVector write(size_t address, const ByteVector &data, bool erase = true)
    {
        if (address + data.size() > bytes.size())
            return {};
        for (size_t i = 0; i < data.size(); ++i, ++address)
        {
            ++writes;
            const size_t page = address / 8;
            if (page < 15 && (bytes[112 + page / 8] & (1 << (page % 8))) && page != 14)
                continue;
            if (page >= 13 && page <= 15 && address != 112 && address != 113)
                ADD_FAILURE() << "Write in the reserved, lock or OTP bytes: " << address;
            EXPECT_TRUE(!erase || page != 14) << "The lock bytes must not be erased";
            bytes[address] = erase ? data[i] : bytes[address] | data[i];
            if (--writesLeft == 0)
                throw CardException("The card left the reader.");
        }
        return read(address - data.size(), data.size());
    }

    ByteVector bytes;
    int writes     = 0;
    int writesLeft = -1;
};

const ByteVector FAILED = {0x63, 0x00};

ByteVector success(ByteVector data)
{
    if (data.empty())
        return FAILED;
    data.insert(data.end(), {0x90, 0x00});
    return data;
}

/// How each reader gives access to the card: the documented APDUs, nothing else.
ByteVector answer(const TopazACSACRCommands &, Memory &card, const ByteVector &apdu)
{
    EXPECT_EQ((ByteVector{0xFF, 0x00, 0x00, 0x00}), ByteVector(apdu.begin(), apdu.begin() + 4));
    EXPECT_EQ((ByteVector{0xD4, 0x40, 0x01}), ByteVector(apdu.begin() + 5, apdu.begin() + 8));
    ByteVector data;
    switch (apdu[8])
    {
    case 0x00:
        data = {card.hr0(), 0x48};
        data.insert(data.end(), card.bytes.begin(), card.bytes.begin() + 120);
        break;
    case 0x01: data = card.read(apdu.at(9), 1); break;
    case 0x53: data = card.write(apdu.at(9), {apdu.at(10)}); break;
    case 0x1A: data = card.write(apdu.at(9), {apdu.at(10)}, false); break;
    default: ADD_FAILURE() << "Command not supported by the PN532";
    }
    if (data.empty())
        return {0xD5, 0x41, 0x01, 0x90, 0x00};
    data.insert(data.begin(), {0xD5, 0x41, 0x00});
    return success(data);
}

ByteVector answer(const TopazSCMCommands &, Memory &card, const ByteVector &apdu)
{
    const ByteVector data(apdu.begin() + (std::min)(apdu.size(), static_cast<size_t>(5)),
                          apdu.end());
    switch (apdu[1])
    {
    case 0x50: return success({card.hr0(), 0x48, 1, 2, 3, 4});
    case 0x54: EXPECT_LT(apdu[3], 120); return success(card.read(apdu[3], 1));
    case 0x56: EXPECT_LT(apdu[3], 120); return success(card.write(apdu[3], data));
    case 0x58: return success(card.write(apdu[3], data, false));
    case 0x5C: return success(card.read(apdu[3] * 8, 8));
    case 0x5E: EXPECT_EQ(8u, data.size()); return success(card.write(apdu[3] * 8, data));
    default: ADD_FAILURE(); return FAILED;
    }
}

ByteVector answer(const TopazSpringCardCommands &, Memory &card, const ByteVector &apdu)
{
    if (apdu[1] == 0xCA)
        return success({card.hr0(), 0x48, 1, 2, 3, 4, 5, 6, 7});
    const size_t address = ((apdu[2] & 0x7F) << 8) | apdu[3];
    if (apdu[1] == 0xB0)
    {
        if (apdu[4] == 0 && address == 0)
            return success(card.read(0, 120));
        // READ8
        return card.bytes.size() == TOPAZ96 || apdu[4] != 8 ? FAILED
                                                            : success(card.read(address, 8));
    }
    const ByteVector data(apdu.begin() + 5, apdu.end());
    if (data.size() != 1 && (card.bytes.size() == TOPAZ96 || data.size() != 8))
        return FAILED;
    return card.write(address, data, (apdu[2] & 0x80) == 0).empty() ? FAILED
                                                                    : ByteVector{0x90, 0x00};
}

ByteVector answer(const TopazPCSCCommands &, Memory &card, const ByteVector &apdu)
{
    const size_t address = (apdu[2] << 8) | apdu[3];
    if (apdu[1] == 0xB0)
        return success(card.read(address, apdu[4]));
    return card.write(address, {apdu.begin() + 5, apdu.end()}).empty()
               ? FAILED
               : ByteVector{0x90, 0x00};
}

template <typename Commands>
struct Card
{
    explicit Card(size_t size)
        : memory(size)
        , commands(std::make_shared<Commands>())
        , chip(std::make_shared<TopazChip>())
    {
        transport = std::make_shared<FakeDataTransport>(
            [this](const ByteVector &apdu) { return answer(*commands, memory, apdu); });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);
    }

    std::shared_ptr<NFCTagCardService> nfc() const
    {
        return std::dynamic_pointer_cast<NFCTagCardService>(chip->getService(CST_NFC_TAG));
    }

    std::shared_ptr<StorageCardService> storage() const
    {
        return std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    }

    size_t textLength() const
    {
        const auto message = nfc()->readNDEF();
        return message && message->getRecordCount()
                   ? message->getRecords()[0]->getPayload().size() - 3
                   : 0;
    }

    Memory memory;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<Commands> commands;
    std::shared_ptr<TopazChip> chip;
};

std::shared_ptr<NdefMessage> text(size_t length)
{
    auto message = std::make_shared<NdefMessage>();
    message->addTextRecord(std::string(length, 'a'), "en");
    return message;
}

std::shared_ptr<TopazLocation> at(int page, int byte = 0)
{
    auto location   = std::make_shared<TopazLocation>();
    location->page  = page;
    location->byte_ = byte;
    return location;
}

template <typename Commands>
struct Topaz : ::testing::Test
{
    // ACS readers only access the first pages.
    static const bool all = !std::is_same<Commands, TopazACSACRCommands>::value;
};

using Readers = ::testing::Types<TopazACSACRCommands, TopazSCMCommands,
                                 TopazSpringCardCommands, TopazPCSCCommands>;
TYPED_TEST_SUITE(Topaz, Readers);
}

TYPED_TEST(Topaz, NumberOfBlocks)
{
    for (const bool formatted : {false, true})
    {
        Card<TypeParam> topaz96(TOPAZ96), topaz512(TOPAZ512);
        if (formatted)
        {
            topaz96.nfc()->writeNDEF(text(1));
            topaz512.nfc()->writeNDEF(text(1));
        }
        EXPECT_EQ(15, topaz96.chip->getNbBlocks(true));
        EXPECT_EQ(this->all ? 64 : 15, topaz512.chip->getNbBlocks(true));
        EXPECT_EQ(this->all ? "Topaz512" : "Topaz",
                  topaz512.chip->getRootLocationNode()->getName());
    }
}

TYPED_TEST(Topaz, NdefOnTopaz96)
{
    Card<TypeParam> card(TOPAZ96);
    EXPECT_FALSE(card.nfc()->readNDEF());
    card.nfc()->writeNDEF(text(5));
    EXPECT_EQ((ByteVector{0xE1, 0x10, 0x0E, 0x00, 0x03}), card.memory.read(8, 5));
    EXPECT_EQ(5u, card.textLength());

    // 92 bytes: the type and length, 7 bytes around the text, and no room for the terminator
    card.nfc()->writeNDEF(text(83));
    EXPECT_EQ(83u, card.textLength());
    const auto before = card.memory.bytes;
    EXPECT_THROW(card.nfc()->writeNDEF(text(84)), LibLogicalAccessException);
    EXPECT_EQ(before, card.memory.bytes);

    card.nfc()->eraseNDEF();
    EXPECT_EQ(0u, card.textLength());
    EXPECT_EQ((ByteVector{0xE1, 0x10, 0x0E, 0x00, 0x03, 0x00, 0xFE}), card.memory.read(8, 7));
}

TYPED_TEST(Topaz, NdefOnTopaz512)
{
    Card<TypeParam> card(TOPAZ512);
    // The biggest message has 462 bytes: 7 of record header, 3 before the text
    const size_t biggest = this->all ? 452 : 83;
    card.nfc()->writeNDEF(text(biggest));
    EXPECT_EQ(biggest, card.textLength());
    EXPECT_THROW(card.nfc()->writeNDEF(text(biggest + 1)), LibLogicalAccessException);
    EXPECT_EQ(biggest, card.textLength());
    if (this->all)
    {
        EXPECT_EQ((ByteVector{0xE1, 0x10, 0x3F, 0x00, 0x01, 0x03, 0xF2, 0x30, 0x33, 0x02, 0x03,
                              0xF0, 0x02, 0x03, 0x03}),
                  card.memory.read(8, 15));
    }
}

TYPED_TEST(Topaz, InterruptedWriteLeavesAnEmptyMessage)
{
    Card<TypeParam> card(TOPAZ96);
    card.nfc()->writeNDEF(text(60));
    card.memory.writesLeft = 40;
    EXPECT_ANY_THROW(card.nfc()->writeNDEF(text(70)));
    EXPECT_EQ(0u, card.textLength());
}

TYPED_TEST(Topaz, OtherDataAreNotOverwritten)
{
    Card<TypeParam> card(TOPAZ96);
    card.memory.bytes[8] = 0x42;
    const auto before    = card.memory.bytes;
    EXPECT_FALSE(card.nfc()->readNDEF());
    EXPECT_THROW(card.nfc()->writeNDEF(text(5)), LibLogicalAccessException);
    card.nfc()->eraseNDEF();
    EXPECT_EQ(before, card.memory.bytes);

    // Read-only capability container
    const ByteVector cc = {0xE1, 0x10, 0x0E, 0x0F, 0x03, 0x00, 0xFE, 0x00};
    std::copy(cc.begin(), cc.end(), card.memory.bytes.begin() + 8);
    EXPECT_THROW(card.nfc()->writeNDEF(text(5)), LibLogicalAccessException);
    EXPECT_THROW(card.nfc()->eraseNDEF(), LibLogicalAccessException);
    EXPECT_EQ(0, card.memory.writes);
}

TYPED_TEST(Topaz, Storage)
{
    Card<TypeParam> card(TOPAZ96);
    const ByteVector data(20, 0xAB);
    card.storage()->writeData(at(3), nullptr, nullptr, data, CB_AUTOSWITCHAREA);
    EXPECT_EQ(data, card.storage()->readData(at(3), nullptr, 20, CB_AUTOSWITCHAREA));

    // The bytes before the location are kept.
    card.storage()->writeData(at(3, 4), nullptr, nullptr, {1, 2, 3, 4}, CB_DEFAULT);
    EXPECT_EQ((ByteVector{0xAB, 0xAB, 0xAB, 0xAB, 1, 2, 3, 4}), card.memory.read(24, 8));

    card.storage()->writeData(at(4), nullptr, nullptr, {5}, CB_DEFAULT);
    EXPECT_EQ((ByteVector{5, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB}),
              card.memory.read(32, 8));

    // From page 11: until the reserved ones
    const auto before = card.memory.bytes;
    EXPECT_THROW(card.storage()->writeData(at(11), nullptr, nullptr, ByteVector(17, 0xFF),
                                           CB_AUTOSWITCHAREA),
                 std::invalid_argument);
    EXPECT_EQ(before, card.memory.bytes);
    card.storage()->writeData(at(11), nullptr, nullptr, ByteVector(16, 0xFF),
                              CB_AUTOSWITCHAREA);
    std::dynamic_pointer_cast<TopazStorageCardService>(card.storage())->erase();
    EXPECT_EQ(ByteVector(96, 0x00), card.memory.read(8, 96));
}

TEST(TopazLock, SimulatedLock)
{
    const auto check = [](auto card) {
        auto lock      = std::make_shared<TopazAccessInfo>();
        lock->lockPage = true;
        for (const int page : {3, 9})
        {
            card->storage()->writeData(at(page), nullptr, lock, ByteVector(8, 0x11), CB_DEFAULT);
            EXPECT_EQ(ByteVector(8, 0x11), card->memory.read(page * 8, 8));
        }
        EXPECT_EQ((ByteVector{0x09, 0x62}), card->memory.read(112, 2));
        const int writes = card->memory.writes;
        EXPECT_THROW(card->storage()->writeData(at(14), nullptr, lock, ByteVector(8, 0x00),
                                                CB_DEFAULT),
                     std::invalid_argument);
        card->commands->lockPage(3); // Already done
        for (const int page : {0, 13, 14, 15, 16})
            EXPECT_THROW(card->commands->lockPage(page), std::invalid_argument);
        EXPECT_EQ(writes, card->memory.writes);
    };
    check(std::make_shared<Card<TopazACSACRCommands>>(TOPAZ96));
    check(std::make_shared<Card<TopazSCMCommands>>(TOPAZ96));
    check(std::make_shared<Card<TopazSpringCardCommands>>(TOPAZ96));

    // Not documented on the other readers: not silently ignored anymore
    Card<TopazPCSCCommands> card(TOPAZ96);
    EXPECT_THROW(card.commands->lockPage(3), LibLogicalAccessException);
    EXPECT_EQ(0, card.memory.writes);
}

TEST(TopazLock, WritesOnLockedPagesAreErrors)
{
    Card<TopazACSACRCommands> acs(TOPAZ96);
    Card<TopazSCMCommands> scm(TOPAZ96);
    acs.commands->lockPage(3);
    scm.commands->lockPage(3);
    EXPECT_THROW(acs.commands->writePage(3, {0x42}), CardException);
    EXPECT_THROW(scm.commands->writePage(3, {0x42}), CardException);
}

TEST(TopazACSACR, FramesOfTheManual)
{
    // ACR122U manual, 7.4: memory address 08h
    Card<TopazACSACRCommands> card(TOPAZ96);
    const auto &sent = card.transport->sent;
    card.commands->readPage(1);
    EXPECT_EQ((ByteVector{0xFF, 0x00, 0x00, 0x00, 0x05, 0xD4, 0x40, 0x01, 0x01, 0x08}), sent[0]);
    card.commands->writePage(1, {0xFF});
    EXPECT_EQ((ByteVector{0xFF, 0x00, 0x00, 0x00, 0x06, 0xD4, 0x40, 0x01, 0x53, 0x08, 0xFF}),
              sent.back());
    EXPECT_THROW(card.commands->readPage(16), std::invalid_argument);
}

TEST(Topaz512, ReservedAreasOfOtherTagsAreSkipped)
{
    // A memory control TLV that reserves 4 bytes at 136
    Card<TopazSCMCommands> card(TOPAZ512);
    const ByteVector header = {0xE1, 0x10, 0x3F, 0x00, 0x02, 0x03, 0x88,
                               0x04, 0x04, 0x03, 0x00, 0xFE, 0x00};
    std::copy(header.begin(), header.end(), card.memory.bytes.begin() + 8);
    std::fill_n(card.memory.bytes.begin() + 136, 4, 0x77);
    card.nfc()->writeNDEF(text(300));
    EXPECT_EQ(300u, card.textLength());
    EXPECT_EQ(ByteVector(4, 0x77), card.memory.read(136, 4));
}

TEST(TopazAccessInfo, Equality)
{
    TopazAccessInfo a, b;
    EXPECT_TRUE(a == b);
    b.lockPage = true;
    EXPECT_FALSE(a == b);
}

TEST(TopazSpringCard, ReaderUsesItsCommands)
{
    const auto chip = std::make_shared<SpringCardReaderUnit>("Test")->createChip("Topaz");
    ASSERT_TRUE(chip);
    EXPECT_TRUE(std::dynamic_pointer_cast<TopazSpringCardCommands>(chip->getCommands()));
}

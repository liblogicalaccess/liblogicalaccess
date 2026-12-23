/**
 * ISO 15693 cards (Tag-it, iCode 2, Infineon my-d vicinity...) on PC/SC readers, with a
 * simulated Omnikey 5x21 reader (Contactless Smart Card Reader Developer Guide, chapter 10).
 */

#include <gtest/gtest.h>

#include <map>
#include <memory>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693location.hpp>
#include <logicalaccess/plugins/cards/tagit/tagitcommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/pcsc/atrparser.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/iso15693acsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/iso15693pcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/iso15693springcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/acsacrreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/springcardreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{
const size_t BLOCK_SIZE = 4;

struct Card
{
    explicit Card(size_t nbBlocks = 28)
        : memory(nbBlocks * BLOCK_SIZE)
        , status(nbBlocks, 0x00)
    {
        for (size_t i = 0; i < memory.size(); ++i)
            memory[i] = static_cast<unsigned char>(i);

        transport = std::make_shared<FakeDataTransport>(
            [this](const ByteVector &apdu) { return answer(apdu); });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands = std::make_shared<ISO15693PCSCCommands>();
        commands->setReaderCardAdapter(adapter);
        chip = std::make_shared<ISO15693Chip>();
        chip->setCommands(commands);
    }

    ByteVector answer(const ByteVector &apdu)
    {
        const ByteVector ok = {0x90, 0x00}, locked = {0x62, 0x82},
                         notFound = {0x6A, 0x82}, notSupported = {0x6A, 0x81};
        const size_t block = (apdu[2] << 8) | apdu[3];
        if (apdu[1] == 0xB0)
        {
            const size_t start = block * BLOCK_SIZE;
            // Le = 0 reads until the end of the card, or a single block on other readers.
            const size_t all = readsOneBlock ? BLOCK_SIZE : memory.size() - start;
            if (start >= memory.size())
                return notFound;
            const size_t size = apdu[4] ? apdu[4] : all;
            if (start + size > memory.size())
                return notFound;
            ByteVector ret(memory.begin() + start, memory.begin() + start + size);
            ret.insert(ret.end(), ok.begin(), ok.end());
            return ret;
        }
        if (apdu[1] == 0xD6)
        {
            EXPECT_EQ(apdu.size() - 5, apdu[4]);
            EXPECT_EQ(BLOCK_SIZE, apdu[4]) << "Some readers only write one block";
            if (block >= status.size())
                return notFound;
            if (status[block])
                return locked;
            std::copy(apdu.begin() + 5, apdu.end(), memory.begin() + block * BLOCK_SIZE);
            return ok;
        }
        if (apdu[2] == 0x04)
        {
            if (!hasMemorySize)
                return notSupported;
            return {static_cast<unsigned char>(status.size() - 1), BLOCK_SIZE - 1, 0x90, 0x00};
        }
        if (apdu[2] != 0x00)
            return emptyAnswers ? ok : ByteVector{0x42, 0x90, 0x00};
        if (apdu[3] == 0x03)
        {
            if (emptyAnswers)
                return ok;
            return {status[apdu[9]], 0x90, 0x00};
        }
        return systemLocked ? locked : ok;
    }

    std::shared_ptr<StorageCardService> storage() const
    {
        return std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    }

    ByteVector block(size_t i) const
    {
        return {memory.begin() + i * BLOCK_SIZE, memory.begin() + (i + 1) * BLOCK_SIZE};
    }

    ByteVector memory;
    ByteVector status;
    bool hasMemorySize = true;
    bool readsOneBlock = false;
    bool systemLocked  = false;
    bool emptyAnswers  = false;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<ISO15693PCSCCommands> commands;
    std::shared_ptr<ISO15693Chip> chip;
};

std::shared_ptr<ISO15693Location> at(int block)
{
    auto location   = std::make_shared<ISO15693Location>();
    location->block = block;
    return location;
}
}

TEST(ISO15693, CommandsFollowTheOmnikeyGuide)
{
    Card card;
    const auto &sent = card.transport->sent;
    card.commands->lockBlock(5);
    EXPECT_EQ((ByteVector{0xFF, 0x30, 0x00, 0x02, 0x05, 0x01, 0x00, 0x00, 0x00, 0x05}),
              sent.back());
    card.commands->writeAFI(0x12);
    EXPECT_EQ((ByteVector{0xFF, 0x30, 0x00, 0x01, 0x04, 0x01, 0x02, 0x00, 0x12}),
              sent.back());
    card.commands->lockDSFID();
    EXPECT_EQ((ByteVector{0xFF, 0x30, 0x00, 0x02, 0x03, 0x01, 0x03, 0x00}), sent.back());

    const auto info = card.commands->getSystemInformation();
    EXPECT_TRUE(info.hasVICCMemorySize);
    EXPECT_EQ(28, info.nbBlocks);
    EXPECT_EQ(4, info.blockSize);
    EXPECT_EQ(0x42, info.AFI);
}

TEST(ISO15693, LockedFieldsAreErrors)
{
    Card card;
    card.systemLocked = true;
    EXPECT_THROW(card.commands->writeAFI(0x12), CardException);
    EXPECT_THROW(card.commands->lockAFI(), CardException);
    EXPECT_THROW(card.commands->writeDSFID(0x12), CardException);
    EXPECT_THROW(card.commands->lockDSFID(), CardException);
    EXPECT_THROW(card.commands->lockBlock(1), CardException);
    card.status[3] = 0x01;
    EXPECT_THROW(card.commands->writeBlock(3, ByteVector(4, 0xAB)), CardException);
}

TEST(ISO15693, AnswersWithoutData)
{
    Card card;
    card.emptyAnswers = true;
    EXPECT_THROW(card.commands->getSecurityStatus(0), CardException);
    const auto info = card.commands->getSystemInformation();
    EXPECT_FALSE(info.hasAFI);
    EXPECT_FALSE(info.hasDSFID);
    EXPECT_FALSE(info.hasICReference);
}

TEST(ISO15693, ReadsTheRequestedLength)
{
    // With the memory size, or with the size of the block read.
    for (const bool hasMemorySize : {true, false})
    {
        Card card;
        card.hasMemorySize = hasMemorySize;
        card.readsOneBlock = !hasMemorySize;
        EXPECT_EQ((ByteVector{8, 9, 10, 11, 12, 13}),
                  card.storage()->readData(at(2), nullptr, 6, CB_DEFAULT));
        EXPECT_EQ((ByteVector{8, 9}),
                  card.storage()->readData(at(2), nullptr, 2, CB_DEFAULT));
        EXPECT_EQ(card.memory,
                  card.storage()->readData(at(0), nullptr, card.memory.size(), CB_DEFAULT));
        EXPECT_ANY_THROW(card.storage()->readData(at(27), nullptr, 5, CB_DEFAULT));
        EXPECT_THROW(card.storage()->readData(at(-1), nullptr, 4, CB_DEFAULT),
                     std::invalid_argument);
    }
}

TEST(ISO15693, WritesBlockByBlock)
{
    Card card;
    card.storage()->writeData(at(2), nullptr, nullptr, ByteVector(6, 0xAB), CB_DEFAULT);
    EXPECT_EQ(ByteVector(4, 0xAB), card.block(2));
    // The end of the last block is kept.
    EXPECT_EQ((ByteVector{0xAB, 0xAB, 14, 15}), card.block(3));
    EXPECT_EQ((ByteVector{16, 17, 18, 19}), card.block(4));

    // More than the 255 bytes of a short APDU
    Card big(100);
    big.storage()->writeData(at(1), nullptr, nullptr, ByteVector(300, 0xCD), CB_DEFAULT);
    EXPECT_EQ(ByteVector(300, 0xCD),
              big.storage()->readData(at(1), nullptr, 300, CB_DEFAULT));
}

TEST(ISO15693, DataThatDoesNotFitIsNotWritten)
{
    for (const bool hasMemorySize : {true, false})
    {
        Card card;
        card.hasMemorySize = hasMemorySize;
        card.readsOneBlock = !hasMemorySize;
        const ByteVector before = card.memory;
        for (const size_t size : {5, 8})
            EXPECT_ANY_THROW(card.storage()->writeData(
                at(27), nullptr, nullptr, ByteVector(size, 0xAB), CB_DEFAULT));
        EXPECT_EQ(before, card.memory);
    }
}

TEST(ISO15693, EraseClearsTheBlockOrFails)
{
    Card card;
    card.storage()->erase(at(2), nullptr);
    EXPECT_EQ(ByteVector(4, 0x00), card.block(2));
    EXPECT_EQ((ByteVector{12, 13, 14, 15}), card.block(3));

    Card noSize;
    noSize.hasMemorySize = false;
    noSize.readsOneBlock = true;
    noSize.storage()->erase(at(2), nullptr);
    EXPECT_EQ(ByteVector(4, 0x00), noSize.block(2));

    // The size of a block can't be known.
    Card unknown;
    unknown.hasMemorySize = false;
    EXPECT_THROW(unknown.storage()->erase(at(2), nullptr), CardException);
    EXPECT_EQ((ByteVector{8, 9, 10, 11}), unknown.block(2));
}

TEST(ISO15693, WithoutCommands)
{
    // Readers that only give the identifier of the card
    auto chip    = std::make_shared<ISO15693Chip>();
    auto storage = std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    ASSERT_TRUE(storage);
    EXPECT_THROW(storage->readData(at(0), nullptr, 4, CB_DEFAULT), CardException);
    EXPECT_THROW(storage->erase(at(0), nullptr), CardException);
}

TEST(TagIt, FactoryLockedBlocksAreLocked)
{
    Card card;
    card.status = {0x00, 0x01, 0x02, 0x03};
    EXPECT_FALSE(TagItCommands::isLocked(card.commands, 0));
    EXPECT_TRUE(TagItCommands::isLocked(card.commands, 1));
    EXPECT_TRUE(TagItCommands::isLocked(card.commands, 2));
    EXPECT_TRUE(TagItCommands::isLocked(card.commands, 3));
}

TEST(ISO15693, ChipsCreatedByPCSCReaders)
{
    const std::map<std::string, std::string> names = {{"ISO15693", "ISO 15693"},
                                                      {"TagIt", "Tag-It"},
                                                      {"iCode2", "iCode2"},
                                                      {"InfineonMYD", "Infineon My-D"}};
    for (const auto &name : names)
    {
        SCOPED_TRACE(name.first);
        auto reader = std::make_shared<PCSCReaderUnit>("Test");
        auto chip   = std::dynamic_pointer_cast<ISO15693Chip>(reader->createChip(name.first));
        ASSERT_TRUE(chip);
        EXPECT_TRUE(chip->getISO15693Commands());

        // The blocks of the card are listed.
        Card card;
        chip->setCommands(card.commands);
        const auto root = chip->getRootLocationNode();
        EXPECT_EQ(name.second, root->getName());
        EXPECT_EQ(28u, root->getChildrens().size());
    }

    // iCode 1 isn't an ISO 15693 card: only its identifier can be read.
    auto reader = std::make_shared<PCSCReaderUnit>("Test");
    auto chip   = reader->createChip("iCode1");
    ASSERT_TRUE(chip);
    EXPECT_EQ("iCode1", chip->getCardType());
    EXPECT_EQ("iCode1", chip->getGenericCardType());
    EXPECT_FALSE(chip->getService(CST_STORAGE));
}

TEST(ISO15693, CardTypeFromTheATR)
{
    const auto type = [](const std::string &standardAndName) {
        return ATRParser::guessCardType("3B8F8001804F0CA000000306" + standardAndName +
                                        "0000000000");
    };
    EXPECT_EQ("TagIt", type("0B0012"));
    EXPECT_EQ("iCode2", type("0B0035"));
    EXPECT_EQ("ISO15693", type("0B0014"));
    EXPECT_EQ("ISO15693", type("0B0000"));
    EXPECT_EQ("ISO15693", type("0BFFD0"));
    // my-d vicinity: SRF55V10P, V02P, V10S, V02S and my-d light
    for (const std::string code : {"000E", "000F", "0010", "0011", "002B"})
        EXPECT_EQ("InfineonMYD", type("0B" + code)) << code;
    // The my-d proximity and NFC are ISO 14443 cards.
    EXPECT_NE("InfineonMYD", type("030029"));
    EXPECT_NE("InfineonMYD", type("03000E"));
}

namespace
{
/// A card on a reader that passes the ISO 15693-3 frames.
template <typename Commands>
struct NativeCard
{
    NativeCard()
    {
        transport = std::make_shared<FakeDataTransport>([this](const ByteVector &apdu) {
            ByteVector ret;
            if (apdu[1] == 0xCA)
                ret = uidMsbFirst ? ByteVector(uid.rbegin(), uid.rend()) : uid;
            else
            {
                ret = body;
                if (withFlags)
                    ret.insert(ret.begin(), 0x00);
            }
            if (apdu[1] != 0xCA && error)
                ret = {0x01, error};
            ret.push_back(0x90);
            ret.push_back(0x00);
            return ret;
        });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands.setReaderCardAdapter(adapter);
    }

    ByteVector uid       = {0x01, 0x02, 0x03, 0x04, 0x05, 0x01, 0x04, 0xE0};
    bool uidMsbFirst     = true;
    bool withFlags       = true;
    unsigned char error  = 0;
    ByteVector body;
    std::shared_ptr<FakeDataTransport> transport;
    Commands commands;
};
}

TEST(ISO15693SpringCard, CommandsAreEncapsulated)
{
    NativeCard<ISO15693SpringCardCommands> card;
    const auto &sent = card.transport->sent;
    for (const bool msbFirst : {true, false})
    {
        card.uidMsbFirst = msbFirst;
        card.commands.lockBlock(5);
        EXPECT_EQ((ByteVector{0xFF, 0xFE, 0x04, 0x08, 0x0B, 0x22, 0x22, 0x01, 0x02, 0x03,
                              0x04, 0x05, 0x01, 0x04, 0xE0, 0x05}),
                  sent.back());
    }
    // Tag-it needs the option flag.
    card.uid[6] = 0x07;
    card.commands.writeAFI(0x12);
    EXPECT_EQ((ByteVector{0xFF, 0xFE, 0x04, 0x08, 0x0B, 0x62, 0x27, 0x01, 0x02, 0x03, 0x04,
                          0x05, 0x01, 0x07, 0xE0, 0x12}),
              sent.back());
    EXPECT_THROW(card.commands.stayQuiet(), LibLogicalAccessException);
    EXPECT_THROW(card.commands.lockBlock(256), std::invalid_argument);
}

TEST(ISO15693ACSACR, CommandsUseThePassThrough)
{
    NativeCard<ISO15693ACSACRCommands> card;
    const auto &sent = card.transport->sent;
    card.commands.stayQuiet(); // Example 1 of the ACR1552U manual
    EXPECT_EQ((ByteVector{0xFF, 0xFB, 0x00, 0x22, 0x09, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05,
                          0x01, 0x04, 0xE0}),
              sent.back());
    card.commands.lockDSFID();
    EXPECT_EQ(0x2A, sent.back()[5]);
    card.uid[6] = 0x07;
    card.commands.lockAFI();
    EXPECT_EQ(0x62, sent.back()[3]);
    EXPECT_EQ(0x28, sent.back()[5]);
}

TEST(ISO15693SpringCard, ErrorsOfTheCard)
{
    NativeCard<ISO15693SpringCardCommands> card;
    card.error = 0x12;
    EXPECT_THROW(card.commands.lockBlock(5), CardException);
    EXPECT_THROW(card.commands.writeAFI(5), CardException);
    EXPECT_THROW(card.commands.getSecurityStatus(5), CardException);
    const auto info = card.commands.getSystemInformation();
    EXPECT_FALSE(info.hasVICCMemorySize);
    EXPECT_FALSE(info.hasAFI);
}

TEST(ISO15693SpringCard, SystemInformationAndSecurityStatus)
{
    // The manuals don't tell whether the answer has the flags.
    for (const bool withFlags : {true, false})
    {
        NativeCard<ISO15693SpringCardCommands> card;
        card.withFlags = withFlags;
        card.body      = {0x0F};
        card.body.insert(card.body.end(), card.uid.begin(), card.uid.end());
        const size_t complete = card.body.size();
        card.body.insert(card.body.end(), {0xAA, 0xBB, 27, 3, 0x01});
        auto info = card.commands.getSystemInformation();
        EXPECT_TRUE(info.hasDSFID && info.hasAFI && info.hasVICCMemorySize &&
                    info.hasICReference);
        EXPECT_EQ(0xAA, info.DSFID);
        EXPECT_EQ(0xBB, info.AFI);
        EXPECT_EQ(28, info.nbBlocks);
        EXPECT_EQ(4, info.blockSize);
        EXPECT_EQ(0x01, info.ICReference);

        // Only the memory size, then an answer cut before the fields
        card.body[0] = 0x04;
        card.body.erase(card.body.begin() + complete, card.body.begin() + complete + 2);
        info = card.commands.getSystemInformation();
        EXPECT_FALSE(info.hasDSFID || info.hasAFI || info.hasICReference);
        EXPECT_EQ(28, info.nbBlocks);
        card.body.resize(complete);
        EXPECT_FALSE(card.commands.getSystemInformation().hasVICCMemorySize);

        card.body = {0x01};
        EXPECT_EQ(0x01, card.commands.getSecurityStatus(5));
        card.body = {0x00};
        EXPECT_EQ(0x00, card.commands.getSecurityStatus(5));
    }
}

TEST(ISO15693SpringCard, MemorySizeOfChipsWithoutSystemInformation)
{
    NativeCard<ISO15693SpringCardCommands> card;
    const std::vector<std::pair<ByteVector, int>> chips = {
        {{0x40, 0x05}, 56}, {{0x50, 0x05}, 56}, {{0x00, 0x05}, 248},
        {{0x10, 0x05}, 248}, {{0xC0, 0x07}, 8}, {{0xC5, 0x07}, 8}};
    for (const auto &chip : chips)
    {
        card.uid[5]     = chip.first[0];
        card.uid[6]     = chip.first[1];
        const auto info = card.commands.getSystemInformation();
        EXPECT_TRUE(info.hasVICCMemorySize);
        EXPECT_EQ(chip.second, info.nbBlocks);
        EXPECT_EQ(4, info.blockSize);
    }
}

TEST(ISO15693, CommandsDependOnTheReader)
{
    const auto commands = [](std::shared_ptr<PCSCReaderUnit> reader) {
        return reader->createChip("iCode2")->getCommands();
    };
    EXPECT_TRUE(std::dynamic_pointer_cast<ISO15693SpringCardCommands>(
        commands(std::make_shared<SpringCardReaderUnit>("SpringCard"))));
    EXPECT_TRUE(std::dynamic_pointer_cast<ISO15693ACSACRCommands>(
        commands(std::make_shared<ACSACRReaderUnit>("ACS ACR1552"))));
}

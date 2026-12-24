/**
 * ISO 15693 cards (Tag-it, iCode 2, Infineon my-d vicinity...) on PC/SC readers, with a
 * simulated Omnikey 5x21 reader (Contactless Smart Card Reader Developer Guide, chapter 10).
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <memory>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/icode2/icode2commands.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693location.hpp>
#include <logicalaccess/plugins/cards/stmlri/st25chip.hpp>
#include <logicalaccess/plugins/cards/stmlri/stmicrocommands.hpp>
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
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/nfctag/ndefrecord.hpp>
#include <logicalaccess/services/nfctag/nfctagcardservice.hpp>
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
                                                      {"InfineonMYD", "Infineon My-D"},
                                                      {"ST25", "ST25"},
                                                      {"StmLri512", "STM LRI512"}};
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
    EXPECT_EQ("ISO15693", type("0B0013")); // ST: the identifier tells the model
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
    EXPECT_THROW(card.commands.lockBlock(0x10000), std::invalid_argument);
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

namespace
{
std::shared_ptr<NFCTagCardService> ndef(const Card &card)
{
    return std::dynamic_pointer_cast<NFCTagCardService>(card.chip->getService(CST_NFC_TAG));
}

std::shared_ptr<NdefMessage> text(size_t size)
{
    auto message = std::make_shared<NdefMessage>();
    message->addTextRecord(std::string(size, 'a'), "en");
    return message;
}
}

TEST(NFCTag5, FormatsWritesAndReads)
{
    for (const size_t size : {1, 3, 100, 247, 248, 260})
    {
        SCOPED_TRACE(size);
        Card card(80);
        card.memory.assign(card.memory.size(), 0x00);
        EXPECT_FALSE(ndef(card)->readNDEF());
        const auto message = text(size);
        ndef(card)->writeNDEF(message);
        EXPECT_EQ((ByteVector{0xE1, 0x40, 39, 0x00}), card.block(0));
        const ByteVector tlv = NdefMessage::NdefMessageToTLV(message);
        EXPECT_EQ(tlv, ByteVector(card.memory.begin() + 4, card.memory.begin() + 4 + tlv.size()));
        const auto read = ndef(card)->readNDEF();
        ASSERT_TRUE(read);
        EXPECT_EQ(message->encode(), read->encode());

        ndef(card)->eraseNDEF();
        EXPECT_EQ((ByteVector{0xE1, 0x40, 39, 0x00}), card.block(0));
        ASSERT_TRUE(ndef(card)->readNDEF());
        EXPECT_TRUE(ndef(card)->readNDEF()->getRecords().empty());
    }
}

TEST(NFCTag5, OnlyWritesOnNdefCards)
{
    Card card; // Other data
    ByteVector before = card.memory;
    EXPECT_FALSE(ndef(card)->readNDEF());
    EXPECT_THROW(ndef(card)->writeNDEF(text(1)), LibLogicalAccessException);
    ndef(card)->eraseNDEF();
    EXPECT_EQ(before, card.memory);

    // Read only
    std::copy_n(ByteVector{0xE1, 0x43, 13, 0x01}.begin(), 4, card.memory.begin());
    before = card.memory;
    EXPECT_THROW(ndef(card)->writeNDEF(text(1)), LibLogicalAccessException);
    EXPECT_THROW(ndef(card)->eraseNDEF(), LibLogicalAccessException);
    EXPECT_EQ(before, card.memory);

    // Too long for the card, even if the container gives its whole size
    card.memory[1] = 0x40;
    card.memory[2] = 14;
    before         = card.memory;
    EXPECT_THROW(ndef(card)->writeNDEF(text(98)), LibLogicalAccessException);
    EXPECT_EQ(before, card.memory);
    ndef(card)->writeNDEF(text(94)); // 104 bytes: all that fits
    EXPECT_EQ(text(94)->encode(), ndef(card)->readNDEF()->encode());
}

TEST(NFCTag5, ReadsTheLongCapabilityContainer)
{
    Card card;
    const ByteVector start = {0xE2, 0x40, 0x00, 0x01, 0x00, 0x00, 0x00, 13,
                              0x00, 0x03, 0x03, 0xD0, 0x00, 0x00, 0xFE};
    std::copy(start.begin(), start.end(), card.memory.begin());
    const auto message = ndef(card)->readNDEF();
    ASSERT_TRUE(message);
    EXPECT_EQ(1u, message->getRecords().size());
}

namespace
{
/// A simulated iCode SLIX2 on a SpringCard reader (SL2S2602 data sheet).
struct Slix2
{
    Slix2()
    {
        transport = std::make_shared<FakeDataTransport>([this](const ByteVector &apdu) {
            ByteVector ret;
            if (apdu[1] == 0xCA)
                ret = ByteVector(uid.rbegin(), uid.rend());
            else
                ret = answer(ByteVector(apdu.begin() + 5, apdu.end()));
            // No answer from the card
            const ByteVector sw =
                ret.empty() ? ByteVector{0x6F, 0x01} : ByteVector{0x90, 0x00};
            ret.insert(ret.end(), sw.begin(), sw.end());
            return ret;
        });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands = std::make_shared<ISO15693SpringCardCommands>();
        commands->setReaderCardAdapter(adapter);
    }

    bool isPassword(unsigned char type, const ByteVector &xored)
    {
        for (size_t i = 0; i < 4; ++i)
            if ((xored[i] ^ random[i % 2]) != ((passwords[type] >> (8 * i)) & 0xFF))
                return false;
        return true;
    }

    ByteVector answer(const ByteVector &frame)
    {
        const ByteVector ok = {0x00}, refused = {0x01, 0x0F}, silent = {};
        const bool addressed = (frame[0] & 0x20) != 0;
        const bool option    = (frame[0] & 0x40) != 0;
        EXPECT_EQ(0x04, frame[2]);
        if (destroyed || mute)
            return silent;
        if (addressed && !std::equal(uid.begin(), uid.end(), frame.begin() + 3))
            return silent;
        const ByteVector p(frame.begin() + (addressed ? 11 : 3), frame.end());
        if (privacy && frame[1] != 0xB2 && frame[1] != 0xB3)
            return silent;

        switch (frame[1])
        {
        case 0xB2:
            random[0] = static_cast<unsigned char>(random[0] + 0x11);
            random[1] = static_cast<unsigned char>(random[1] + 0x35);
            return {0x00, random[0], random[1]};
        case 0xB3:
            EXPECT_EQ(5u, p.size());
            EXPECT_TRUE(addressed || p[0] == 0x04);
            if (!isPassword(p[0], ByteVector(p.begin() + 1, p.end())))
            {
                mute = true;
                return silent;
            }
            given |= p[0];
            if (p[0] == 0x04)
                privacy = false;
            return ok;
        case 0xB4:
            EXPECT_EQ(5u, p.size());
            if (!(given & p[0]))
                return refused;
            passwords[p[0]] = p[1] | (p[2] << 8) | (p[3] << 16) |
                              (static_cast<uint32_t>(p[4]) << 24);
            return ok;
        case 0xB9:
        case 0xBA:
            EXPECT_EQ(4u, p.size());
            if (!isPassword(frame[1] == 0xB9 ? 0x08 : 0x04, p))
                return refused;
            (frame[1] == 0xB9 ? destroyed : privacy) = true;
            return ok;
        case 0xA2: eas = true; return ok;
        case 0xA3: eas = false; return ok;
        case 0xA5:
            if (!eas)
                return silent;
            EXPECT_FALSE(option);
            return bytes(32, 0xEA);
        case 0xBD: return bytes(32, 0x51);
        case 0xAB: return {0x00, 20, 0x21, 0x08, 0x7F, 0x35, 0x00, 0x00};
        default: return ok;
        }
    }

    static ByteVector bytes(size_t size, unsigned char value)
    {
        ByteVector ret(size + 1, value);
        ret[0] = 0x00;
        return ret;
    }

    ByteVector uid    = {0x01, 0x02, 0x03, 0x04, 0x05, 0x01, 0x04, 0xE0};
    ByteVector random = {0x12, 0x34};
    std::map<unsigned char, uint32_t> passwords = {
        {0x01, 0}, {0x02, 0}, {0x04, 0x0F0F0F0F}, {0x08, 0x0F0F0F0F}, {0x10, 0}};
    int given      = 0;
    bool mute      = false;
    bool privacy   = false;
    bool destroyed = false;
    bool eas       = false;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<ISO15693SpringCardCommands> commands;
};

/// What a chip receives, without the header of the reader.
ByteVector lastFrame(const std::shared_ptr<FakeDataTransport> &transport)
{
    const ByteVector &apdu = transport->sent.back();
    return ByteVector(apdu.begin() + 5, apdu.end());
}

/// An addressed iCode command.
ByteVector icode(unsigned char flags, unsigned char command, const ByteVector &parameters)
{
    ByteVector ret = {flags, command, 0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x01, 0x04, 0xE0};
    ret.insert(ret.end(), parameters.begin(), parameters.end());
    return ret;
}
}

TEST(ICode2, Frames)
{
    Slix2 card;
    ICode2Commands icode2(card.commands);
    const auto expect = [&](unsigned char flags, unsigned char command,
                            const ByteVector &parameters) {
        EXPECT_EQ(icode(flags, command, parameters), lastFrame(card.transport));
    };
    icode2.lockPassword(ICode2Commands::PASSWORD_DESTROY);
    expect(0x22, 0xB5, {0x08});
    icode2.enable64BitProtection();
    expect(0x22, 0xBB, {});
    icode2.protectPages(20, ICode2Commands::PROTECT_LOW_WRITE |
                                ICode2Commands::PROTECT_HIGH_READ);
    expect(0x22, 0xB6, {20, 0x12});
    icode2.lockPagesProtection(20);
    expect(0x22, 0xB7, {20});
    icode2.lockEAS();
    expect(0x22, 0xA4, {});
    icode2.writeEASID(0x1234);
    expect(0x22, 0xA7, {0x34, 0x12});
    icode2.protectEAS();
    expect(0x22, 0xA6, {});
    icode2.protectAFI();
    expect(0x62, 0xA6, {});
    EXPECT_THROW(icode2.protectPages(79, 0), std::invalid_argument);
    EXPECT_THROW(icode2.protectPages(0, 0x04), std::invalid_argument);
    EXPECT_THROW(icode2.presetCounter(1, false), std::invalid_argument);
}

TEST(ICode2, InformationSignatureAndEAS)
{
    Slix2 card;
    ICode2Commands icode2(card.commands);
    EXPECT_EQ(ByteVector(32, 0x51), icode2.readSignature());
    const auto info = icode2.getNXPSystemInformation();
    EXPECT_EQ(20, info.protectionPointer);
    EXPECT_EQ(0x21, info.protection);
    EXPECT_EQ(0x08, info.lockBits);
    EXPECT_EQ(0x357Fu, info.features);

    EXPECT_ANY_THROW(icode2.getEASSequence());
    icode2.setEAS();
    EXPECT_EQ(ByteVector(32, 0xEA), icode2.getEASSequence());
    icode2.resetEAS();
    EXPECT_ANY_THROW(icode2.getEASSequence());
}

TEST(ICode2, Passwords)
{
    Slix2 card;
    ICode2Commands icode2(card.commands);
    EXPECT_THROW(icode2.changePassword(ICode2Commands::PASSWORD_READ, 0x12345678),
                 CardException);
    icode2.setPassword(ICode2Commands::PASSWORD_READ, 0);
    icode2.changePassword(ICode2Commands::PASSWORD_READ, 0x12345678);
    EXPECT_EQ(icode(0x22, 0xB4, {0x01, 0x78, 0x56, 0x34, 0x12}), lastFrame(card.transport));
    icode2.setPassword(ICode2Commands::PASSWORD_READ, 0x12345678);
    EXPECT_ANY_THROW(icode2.setPassword(ICode2Commands::PASSWORD_READ, 0x12345679));
}

// Privacy, destroy and kill are only for simulated cards: never add them to the tests that
// use a real reader.
TEST(ICode2, SimulatedPrivacy)
{
    Slix2 card;
    ICode2Commands icode2(card.commands);
    EXPECT_THROW(icode2.enablePrivacy(0x12345678), CardException);
    EXPECT_FALSE(card.privacy);
    icode2.enablePrivacy(0x0F0F0F0F);
    EXPECT_TRUE(card.privacy);
    EXPECT_ANY_THROW(icode2.readSignature());

    // The identifier can't be read in this mode.
    const size_t before = card.transport->sent.size();
    icode2.disablePrivacy(0x0F0F0F0F);
    EXPECT_FALSE(card.privacy);
    ASSERT_EQ(before + 2, card.transport->sent.size());
    EXPECT_EQ((ByteVector{0xFF, 0xFE, 0x04, 0x08, 0x03, 0x02, 0xB2, 0x04}),
              card.transport->sent[before]);
    EXPECT_EQ(8u, lastFrame(card.transport).size());
    EXPECT_EQ(0x02, lastFrame(card.transport)[0]);
    icode2.readSignature();
}

TEST(ICode2, SimulatedDestroy)
{
    Slix2 card;
    ICode2Commands icode2(card.commands);
    EXPECT_THROW(icode2.destroy(0x12345678), CardException);
    EXPECT_FALSE(card.destroyed);
    icode2.destroy(0x0F0F0F0F);
    EXPECT_TRUE(card.destroyed);
    EXPECT_ANY_THROW(icode2.readSignature());
}

TEST(TagIt, SimulatedKillAndPasswordWrite)
{
    // Examples of the TI document SLOA141, 5.18 and 5.19 (one subcarrier here)
    NativeCard<ISO15693SpringCardCommands> card;
    const std::shared_ptr<ISO15693Commands> commands(&card.commands, [](void *) {});
    card.uid = {0xA8, 0x47, 0xC2, 0x09, 0xA5, 0xC4, 0x07, 0xE0};
    TagItCommands::kill(commands, 0x12345678);
    EXPECT_EQ((ByteVector{0x62, 0xA4, 0x07, 0xA8, 0x47, 0xC2, 0x09, 0xA5, 0xC4, 0x07, 0xE0,
                          0x78, 0x56, 0x34, 0x12}),
              lastFrame(card.transport));
    TagItCommands::writeBlockWithPassword(commands, 2, 0x12345678, {1, 2, 3, 4});
    EXPECT_EQ((ByteVector{0x62, 0xA5, 0x07, 0xA8, 0x47, 0xC2, 0x09, 0xA5, 0xC4, 0x07, 0xE0,
                          0x78, 0x56, 0x34, 0x12, 0x02, 1, 2, 3, 4}),
              lastFrame(card.transport));
    EXPECT_THROW(TagItCommands::writeBlockWithPassword(commands, 2, 0, {1, 2, 3}),
                 std::invalid_argument);
}

TEST(ISO15693, CustomCommandsAreOnlySentToTheirChips)
{
    // A4h locks the EAS mode of an iCode, but kills a Tag-it.
    NativeCard<ISO15693ACSACRCommands> tagit;
    tagit.uid[6] = 0x07;
    const std::shared_ptr<ISO15693Commands> commands(&tagit.commands, [](void *) {});
    EXPECT_THROW(ICode2Commands(commands).lockEAS(), CardException);
    ASSERT_EQ(1u, tagit.transport->sent.size()); // Only the identifier
    EXPECT_EQ(0xCA, tagit.transport->sent[0][1]);
    EXPECT_THROW(commands->sendCustomCommand(0x21, 0x07), std::invalid_argument);

    // Omnikey readers can't send them.
    Card card;
    EXPECT_THROW(ICode2Commands(card.commands).setEAS(), LibLogicalAccessException);
    EXPECT_THROW(TagItCommands::kill(card.commands, 0), LibLogicalAccessException);
    EXPECT_TRUE(card.transport->sent.empty());
}

TEST(ISO15693SpringCard, ExtendedCommandsAfterBlock255)
{
    NativeCard<ISO15693SpringCardCommands> card;
    const auto frame = [&] {
        const auto &apdu = card.transport->sent.back();
        return ByteVector(apdu.begin() + 5, apdu.end());
    };
    card.commands.lockBlock(0x0123);
    EXPECT_EQ((ByteVector{0x22, 0x32, 0x01, 0x02, 0x03, 0x04, 0x05, 0x01, 0x04, 0xE0, 0x23,
                          0x01}),
              frame());
    card.body = {0x01};
    EXPECT_EQ(0x01, card.commands.getSecurityStatus(0x0123));
    EXPECT_EQ((ByteVector{0x22, 0x3C, 0x01, 0x02, 0x03, 0x04, 0x05, 0x01, 0x04, 0xE0, 0x23,
                          0x01, 0x00, 0x00}),
              frame());
    card.commands.getSecurityStatus(255);
    EXPECT_EQ((ByteVector{0x22, 0x2C, 0x01, 0x02, 0x03, 0x04, 0x05, 0x01, 0x04, 0xE0, 0xFF,
                          0x00}),
              frame());
}

namespace
{
/// A ST chip that knows its custom commands.
struct STCard
{
    explicit STCard(unsigned char icReference, unsigned char productCode = 0x23)
        : uid{0x01, 0x02, 0x03, 0x04, 0x05, productCode, 0x02, 0xE0}
        , commands(std::make_shared<ISO15693SpringCardCommands>())
        , st(commands)
    {
        transport = std::make_shared<FakeDataTransport>([=](const ByteVector &apdu) {
            ByteVector ret = uid;
            if (apdu[1] != 0xCA)
            {
                const ByteVector frame(apdu.begin() + 5, apdu.end());
                ret = answer(frame, icReference);
            }
            ret.insert(ret.end(), {0x90, 0x00});
            return ret;
        });
        auto adapter = std::make_shared<PCSCReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands->setReaderCardAdapter(adapter);
    }

    ByteVector answer(const ByteVector &frame, unsigned char icReference)
    {
        const ByteVector notSupported = {0x01, 0x01};
        ByteVector info               = {0x00, 0x0B};
        info.insert(info.end(), uid.begin(), uid.end());
        switch (frame[1])
        {
        case 0x2B:
            info.insert(info.end(), {0xAA, 0xBB});
            if (frame[0] & 0x08)
            {
                if (!protocolExtension)
                    return {0x01, 0x03};
                info[1] = 0x0F;
                info.insert(info.end(), {0xFF, 0x07, 0x03});
            }
            else if (nbBlocks <= 256)
            {
                info[1] = 0x0F;
                info.insert(info.end(), {static_cast<unsigned char>(nbBlocks - 1), 0x03});
            }
            info.push_back(icReference);
            return info;
        case 0x3B:
            if (protocolExtension)
                return notSupported;
            EXPECT_EQ((ByteVector{0x22, 0x3B, 0x14}), ByteVector(frame.begin(), frame.begin() + 3));
            info[1] = 0x14;
            info.insert(info.end(), {static_cast<unsigned char>(nbBlocks - 1),
                                     static_cast<unsigned char>((nbBlocks - 1) >> 8), 0x03});
            return info;
        default:;
        }
        EXPECT_GE(frame[1], 0xA0);
        EXPECT_EQ(0x02, frame[2]);
        custom.push_back(frame);
        if (frame[1] == 0xB4)
            return {0x00, 0xE6, 0x1D};
        return frame[1] == 0xA0 ? ByteVector{0x00, 0x34, 0x12} : ByteVector{0x00};
    }

    /// The last command and its parameters, without the identifier
    ByteVector last() const
    {
        ByteVector ret = custom.back();
        if (ret[0] & 0x20)
        {
            EXPECT_EQ(uid, ByteVector(ret.begin() + 3, ret.begin() + 11));
            ret.erase(ret.begin() + 3, ret.begin() + 11);
        }
        return ret;
    }

    ByteVector uid;
    int nbBlocks           = 64;
    bool protocolExtension = false;
    std::vector<ByteVector> custom;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<ISO15693SpringCardCommands> commands;
    STMicroCommands st;
};
}

TEST(ST25, MemorySizeOfTheBigChips)
{
    STCard card(0x49, 0x49);
    card.nbBlocks = 512; // ST25TV16KC
    auto info     = card.commands->getSystemInformation();
    EXPECT_TRUE(info.hasVICCMemorySize);
    EXPECT_EQ(512, info.nbBlocks);
    EXPECT_EQ(4, info.blockSize);
    EXPECT_EQ(0xAA, info.DSFID);
    EXPECT_EQ(0x49, info.ICReference);

    // M24LR64E-R
    card.protocolExtension = true;
    info                   = card.commands->getSystemInformation();
    EXPECT_EQ(2048, info.nbBlocks);
    EXPECT_EQ(4, info.blockSize);
}

TEST(ST25, IsRecognizedFromTheIdentifier)
{
    for (const unsigned char code : {0x08, 0x23, 0x24, 0x27, 0x39, 0x49, 0x53})
    {
        ByteVector uid = {0xE0, 0x02, code, 0x01, 0x02, 0x03, 0x04, 0x05};
        EXPECT_TRUE(ST25Chip::isST25(uid));
        std::reverse(uid.begin(), uid.end());
        EXPECT_TRUE(ST25Chip::isST25(uid));
    }
    EXPECT_FALSE(ST25Chip::isST25({0xE0, 0x04, 0x23, 0x01, 0x02, 0x03, 0x04, 0x05}));
    EXPECT_FALSE(ST25Chip::isST25({0xE0, 0x02, 0x28, 0x01, 0x02, 0x03, 0x04, 0x05}));
    EXPECT_FALSE(ST25Chip::isST25({}));
}

namespace
{
struct ConnectReader : SpringCardReaderUnit
{
    ConnectReader()
        : SpringCardReaderUnit("Test")
    {
    }

    /// What happens when an ISO 15693 card with this identifier is connected.
    std::shared_ptr<Chip> connect(ByteVector uid)
    {
        uid.insert(uid.end(), {0x90, 0x00});
        setDataTransport(
            std::make_shared<FakeDataTransport>([uid](const ByteVector &) { return uid; }));
        return adjustChip(createChip("ISO15693"));
    }
};
}

TEST(ST25, IsDetectedWhenConnected)
{
    const auto reader = std::make_shared<ConnectReader>();
    const ByteVector uid = {0xE0, 0x02, 0x24, 0x01, 0x02, 0x03, 0x04, 0x05};
    const auto chip      = reader->connect(uid);
    ASSERT_TRUE(chip);
    EXPECT_EQ("ST25", chip->getCardType());
    EXPECT_EQ("ISO15693", chip->getGenericCardType());
    EXPECT_EQ(uid, chip->getChipIdentifier());
    EXPECT_TRUE(std::dynamic_pointer_cast<ISO15693Commands>(chip->getCommands()));

    EXPECT_EQ("ISO15693",
              reader->connect({0xE0, 0x04, 0x24, 1, 2, 3, 4, 5})->getCardType());
}

TEST(ST25, Configuration)
{
    STCard tv02k(0x23), tv02kc(0x08), m24lr(0x5A), dv(0x24);
    EXPECT_EQ((ByteVector{0x12}), tv02k.st.readConfiguration({0x03}));
    EXPECT_EQ((ByteVector{0x22, 0xA0, 0x02, 0x03}), tv02k.last());
    EXPECT_EQ((ByteVector{0x34, 0x12}), tv02kc.st.readConfiguration({0x02, 0x01}, 2));
    EXPECT_EQ((ByteVector{0x22, 0xA0, 0x02, 0x02, 0x01}), tv02kc.last());
    EXPECT_EQ((ByteVector{0x12}), m24lr.st.readConfiguration({}));
    EXPECT_EQ((ByteVector{0x22, 0xA0, 0x02}), m24lr.last());

    dv.st.writeConfiguration({0x05}, {0x07});
    EXPECT_EQ((ByteVector{0x22, 0xA1, 0x02, 0x05, 0x07}), dv.last());
    const size_t count = dv.custom.size();
    EXPECT_THROW(dv.st.writeConfiguration({0x05, 0x01}, {0x07}), std::invalid_argument);
    EXPECT_THROW(dv.st.writeConfiguration({0x05}, {0x07, 0x01}), std::invalid_argument);
    EXPECT_THROW(dv.st.readConfiguration({}), std::invalid_argument);
    EXPECT_THROW(m24lr.st.writeConfiguration({}, {0x07}), CardException);
    EXPECT_EQ(count, dv.custom.size());
}

TEST(ST25, Passwords)
{
    STCard dv(0x50), tv02kc(0x08), m24lr(0x4E), dv02k(0x38), tv02k(0x45);
    dv.st.presentPassword(1, 0x1122334455667788);
    EXPECT_EQ((ByteVector{0x22, 0xB3, 0x02, 0x01, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22,
                          0x11}),
              dv.last());
    m24lr.st.writePassword(2, 0x11223344);
    EXPECT_EQ((ByteVector{0x22, 0xB1, 0x02, 0x02, 0x44, 0x33, 0x22, 0x11}), m24lr.last());
    dv02k.st.presentPassword(1, 1, true);
    EXPECT_EQ((ByteVector{0x22, 0xB3, 0x02, 0x01, 0x01, 0, 0, 0, 0, 0, 0, 0}), dv02k.last());

    // Example of the ST25TV02KC data sheet, table 30
    tv02kc.st.presentPassword(1, 0xD0D4, true);
    EXPECT_EQ(0x32, tv02kc.last()[4]);
    EXPECT_EQ(0xCD, tv02kc.last()[5]);
    EXPECT_EQ(12u, tv02kc.last().size());
    tv02kc.st.writePassword(0, 0x00000000);
    EXPECT_EQ((ByteVector{0x22, 0xB1, 0x02, 0x00, 0xE6, 0x1D, 0xE6, 0x1D}), tv02kc.last());

    EXPECT_THROW(tv02k.st.presentPassword(1, 0), CardException);
    EXPECT_THROW(m24lr.st.presentPassword(0, 0), std::invalid_argument);
    EXPECT_THROW(m24lr.st.presentPassword(1, 0x100000000), std::invalid_argument);
    EXPECT_THROW(dv.st.presentPassword(4, 0), std::invalid_argument);
    EXPECT_THROW(dv.st.presentPassword(1, 0, true), std::invalid_argument);
    EXPECT_THROW(dv02k.st.writePassword(1, 0, true), std::invalid_argument);
}

TEST(ST25, CommandsOfAnotherModelAreNotSent)
{
    // A2h enables the EAS mode of a ST25TV02K, and the energy harvesting of a M24LR.
    STCard tv02k(0x23), m24lr(0x5E), unknown(0x99);
    tv02k.st.setEAS();
    EXPECT_EQ((ByteVector{0x22, 0xA2, 0x02}), tv02k.last());
    tv02k.st.resetEAS();
    EXPECT_EQ(0xA3, tv02k.last()[1]);
    tv02k.st.writeEASID(0x1234);
    EXPECT_EQ((ByteVector{0x22, 0xA7, 0x02, 0x34, 0x12}), tv02k.last());
    for (STCard *card : {&m24lr, &unknown})
    {
        EXPECT_THROW(card->st.setEAS(), CardException);
        EXPECT_THROW(card->st.lockEAS(), CardException);
        EXPECT_THROW(card->st.lockKillPassword(), CardException);
        EXPECT_THROW(card->st.writeKillPassword(0), CardException);
        EXPECT_THROW(card->st.kill(0), CardException);
        EXPECT_THROW(card->st.enablePrivacy(0), CardException);
        EXPECT_TRUE(card->custom.empty());
    }
}

TEST(ST25, SimulatedKillAndPrivacy)
{
    STCard lri2k(0x20), tv02kc(0x08);
    lri2k.st.writeKillPassword(0x11223344);
    EXPECT_EQ((ByteVector{0x22, 0xB1, 0x02, 0x00, 0x44, 0x33, 0x22, 0x11}), lri2k.last());
    lri2k.st.lockKillPassword();
    EXPECT_EQ((ByteVector{0x22, 0xB2, 0x02, 0x00, 0x01}), lri2k.last());
    lri2k.st.kill(0x11223344);
    EXPECT_EQ((ByteVector{0x22, 0xA6, 0x02, 0x00, 0x44, 0x33, 0x22, 0x11}), lri2k.last());

    tv02kc.st.kill(0);
    EXPECT_EQ((ByteVector{0x22, 0xA6, 0x02, 0x00, 0xE6, 0x1D, 0xE6, 0x1D}), tv02kc.last());
    tv02kc.st.enablePrivacy(0);
    EXPECT_EQ((ByteVector{0x22, 0xBA, 0x02, 0x03, 0xE6, 0x1D, 0xE6, 0x1D}), tv02kc.last());
    // Not addressed: the card doesn't give its identifier in this mode.
    tv02kc.transport->sent.clear();
    tv02kc.st.disablePrivacy(0);
    EXPECT_EQ((ByteVector{0x02, 0xBA, 0x02, 0x03, 0xE6, 0x1D, 0xE6, 0x1D}), tv02kc.last());
    EXPECT_EQ(2u, tv02kc.transport->sent.size());
}

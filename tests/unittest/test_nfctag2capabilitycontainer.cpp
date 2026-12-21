#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/nfctag2cardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>

using namespace logicalaccess;

namespace
{

/**
 * A Type 2 tag in memory with the property that matters here: page 3 (the capability
 * container) is one-time programmable. A write sets bits, it never clears one. Every
 * write is recorded.
 */
class OtpTagCommands : public MifareUltralightCommands
{
  public:
    explicit OtpTagCommands(ByteVector memory)
        : memory_(std::move(memory))
    {
    }

    ByteVector readPage(int page) override
    {
        return ByteVector(memory_.begin() + page * 4, memory_.begin() + page * 4 + 4);
    }

    void writePage(int page, const ByteVector &buf) override
    {
        if (buf.size() != 4)
        {
            throw std::invalid_argument("a page has four bytes");
        }
        writes_.push_back(page);
        for (int i = 0; i < 4; ++i)
        {
            if (page == 3)
            {
                memory_[page * 4 + i] |= buf[i];
            }
            else
            {
                memory_[page * 4 + i] = buf[i];
            }
        }
    }

    const ByteVector &memory() const
    {
        return memory_;
    }

    const std::vector<int> &writes() const
    {
        return writes_;
    }

    size_t writesToPage(int page) const
    {
        return static_cast<size_t>(std::count(writes_.begin(), writes_.end(), page));
    }

  private:
    ByteVector memory_;
    std::vector<int> writes_;
};

/// The chip says how many blocks it has: the library's own detection asks the card.
class FakeChip : public MifareUltralightChip
{
  public:
    explicit FakeChip(unsigned short nbblocks)
        : nbblocks_(nbblocks)
    {
    }

    unsigned short getNbBlocks(bool = false) override
    {
        return nbblocks_;
    }

  private:
    unsigned short nbblocks_;
};

struct Tag
{
    std::shared_ptr<OtpTagCommands> commands;
    std::shared_ptr<NFCTag2CardService> service;

    ByteVector page(int number) const
    {
        return commands->readPage(number);
    }
};

/// A tag of 135 pages (an NTAG215 has this many) with the given page 3 and data.
Tag makeTag(const ByteVector &page3, unsigned short nbblocks,
            const ByteVector &data = ByteVector())
{
    ByteVector memory(135 * 4, 0x00);
    std::copy(page3.begin(), page3.end(), memory.begin() + 3 * 4);
    std::copy(data.begin(), data.end(), memory.begin() + 4 * 4);

    auto chip     = std::make_shared<FakeChip>(nbblocks);
    auto commands = std::make_shared<OtpTagCommands>(memory);
    commands->setChip(chip);
    chip->setCommands(commands);
    return Tag{commands, std::make_shared<NFCTag2CardService>(chip)};
}

std::shared_ptr<NdefMessage> textMessage(const std::string &text)
{
    auto message = std::make_shared<NdefMessage>();
    message->addTextRecord(text, "en");
    return message;
}

const ByteVector NTAG215_CC = {0xE1, 0x10, 0x3E, 0x00};

} // namespace

// The library works out 126 blocks for an NTAG215 and derived 0x3D from that. The
// factory value is 0x3E, and 0x3E | 0x3D is 0x3F: a larger area than the tag
// advertises, for good.
TEST(NfcTag2CapabilityContainer, WriteNdefKeepsTheCapabilityContainerOfAnInitializedTag)
{
    Tag tag = makeTag(NTAG215_CC, 126, {0x03, 0x04, 0xD8, 0x00, 0x00, 0x00, 0xFE});
    auto message = textMessage("hello");

    tag.service->writeNDEF(message);

    EXPECT_EQ(NTAG215_CC, tag.page(3));
    EXPECT_EQ(0u, tag.commands->writesToPage(3));
    const ByteVector tlv = NdefMessage::NdefMessageToTLV(message);
    const ByteVector written(tag.commands->memory().begin() + 16,
                             tag.commands->memory().begin() + 16 + tlv.size());
    EXPECT_EQ(tlv, written);
}

TEST(NfcTag2CapabilityContainer, WriteNdefFormatsABlankTagOnce)
{
    // 16 blocks is a plain MIFARE Ultralight: (16 - 4) / 2 = 6 units of 8 bytes.
    Tag tag = makeTag({0x00, 0x00, 0x00, 0x00}, 16);

    tag.service->writeNDEF(textMessage("hello"));

    EXPECT_EQ(ByteVector({0xE1, 0x10, 0x06, 0x00}), tag.page(3));
    EXPECT_EQ(1u, tag.commands->writesToPage(3));
}

TEST(NfcTag2CapabilityContainer, WriteNdefDoesNotTouchPageThreeWhenItHoldsOtherData)
{
    Tag tag = makeTag({0x12, 0x34, 0x56, 0x78}, 126);

    EXPECT_THROW(tag.service->writeNDEF(textMessage("hello")), LibLogicalAccessException);

    EXPECT_TRUE(tag.commands->writes().empty());
    EXPECT_EQ(ByteVector({0x12, 0x34, 0x56, 0x78}), tag.page(3));
}

TEST(NfcTag2CapabilityContainer, WriteNdefRefusesAMessageThatDoesNotFit)
{
    // 0x02 = 16 bytes of data area. The message needs more.
    Tag tag = makeTag({0xE1, 0x10, 0x02, 0x00}, 126);

    EXPECT_THROW(tag.service->writeNDEF(textMessage("this text is longer than sixteen bytes")),
                 LibLogicalAccessException);

    EXPECT_TRUE(tag.commands->writes().empty());
}

TEST(NfcTag2CapabilityContainer, WriteNdefRefusesATagThatIsReadOnly)
{
    // The low nibble of the last byte is the write access: 0 free, F none.
    Tag tag = makeTag({0xE1, 0x10, 0x3E, 0x0F}, 126);

    EXPECT_THROW(tag.service->writeNDEF(textMessage("hello")), LibLogicalAccessException);

    EXPECT_TRUE(tag.commands->writes().empty());
}

TEST(NfcTag2CapabilityContainer, WriteCapabilityContainerDoesNothingWhenOneIsThere)
{
    Tag tag = makeTag(NTAG215_CC, 126);

    tag.service->writeCapabilityContainer();
    tag.service->writeCapabilityContainer();

    EXPECT_TRUE(tag.commands->writes().empty());
    EXPECT_EQ(NTAG215_CC, tag.page(3));
}

TEST(NfcTag2CapabilityContainer, WriteCapabilityContainerOfABlankTagIsWrittenOnlyOnce)
{
    Tag tag = makeTag({0x00, 0x00, 0x00, 0x00}, 16);

    tag.service->writeCapabilityContainer();
    tag.service->writeCapabilityContainer();

    EXPECT_EQ(1u, tag.commands->writesToPage(3));
    EXPECT_EQ(ByteVector({0xE1, 0x10, 0x06, 0x00}), tag.page(3));
}

// The old code wrote zeros to page 3. On these tags that clears nothing.
TEST(NfcTag2CapabilityContainer, EraseNdefLeavesTheCapabilityContainerAndEmptiesTheMessage)
{
    auto message = textMessage("hello");
    Tag tag = makeTag(NTAG215_CC, 126, NdefMessage::NdefMessageToTLV(message));

    tag.service->eraseNDEF();

    EXPECT_EQ(NTAG215_CC, tag.page(3));
    EXPECT_EQ(0u, tag.commands->writesToPage(3));
    EXPECT_EQ(ByteVector({0x03, 0x00, 0xFE, 0x00}), tag.page(4));
}

TEST(NfcTag2CapabilityContainer, EraseNdefOfATagWithoutNdefWritesNothing)
{
    Tag tag = makeTag({0x00, 0x00, 0x00, 0x00}, 16);

    tag.service->eraseNDEF();

    EXPECT_TRUE(tag.commands->writes().empty());
}

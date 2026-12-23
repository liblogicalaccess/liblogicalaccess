#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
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
    // An empty NDEF message TLV and the terminator. The fourth byte is behind the
    // terminator and is not looked at by a reader.
    const ByteVector firstPage = tag.page(4);
    EXPECT_EQ(ByteVector({0x03, 0x00, 0xFE}), ByteVector(firstPage.begin(), firstPage.begin() + 3));
}

TEST(NfcTag2CapabilityContainer, EraseNdefLeavesTheLockAndMemoryControlTlvsInFrontOfTheMessage)
{
    // The control TLVs come first and tell where the lock bytes and the reserved
    // memory are. The message starts behind them, at byte 10: here it crosses a page.
    const ByteVector lockControl   = {0x01, 0x03, 0xA0, 0x10, 0x44};
    const ByteVector memoryControl = {0x02, 0x03, 0xF0, 0x30, 0x33};
    ByteVector data = lockControl;
    data.insert(data.end(), memoryControl.begin(), memoryControl.end());
    const ByteVector message = NdefMessage::NdefMessageToTLV(textMessage("hello"));
    data.insert(data.end(), message.begin(), message.end());
    Tag tag = makeTag(NTAG215_CC, 126, data);

    tag.service->eraseNDEF();

    const ByteVector area(tag.commands->memory().begin() + 16,
                          tag.commands->memory().begin() + 16 + 13);
    EXPECT_EQ(ByteVector(data.begin(), data.begin() + 10), ByteVector(area.begin(), area.begin() + 10));
    EXPECT_EQ(ByteVector({0x03, 0x00, 0xFE}), ByteVector(area.begin() + 10, area.end()));
    // Pages 4 and 5 (the control TLVs) are not written; the message starts in page 6.
    EXPECT_EQ(std::vector<int>({6, 7}), tag.commands->writes());
    EXPECT_EQ(NTAG215_CC, tag.page(3));
}

TEST(NfcTag2CapabilityContainer, EraseNdefLeavesTheNullTlvsInFrontOfTheMessage)
{
    ByteVector data = {0x00, 0x00};
    const ByteVector message = NdefMessage::NdefMessageToTLV(textMessage("hello"));
    data.insert(data.end(), message.begin(), message.end());
    Tag tag = makeTag(NTAG215_CC, 126, data);

    tag.service->eraseNDEF();

    const ByteVector area(tag.commands->memory().begin() + 16,
                          tag.commands->memory().begin() + 16 + 5);
    EXPECT_EQ(ByteVector({0x00, 0x00, 0x03, 0x00, 0xFE}), area);
}

TEST(NfcTag2CapabilityContainer, EraseNdefTwiceWritesOnce)
{
    Tag tag = makeTag(NTAG215_CC, 126, NdefMessage::NdefMessageToTLV(textMessage("hello")));

    tag.service->eraseNDEF();
    const size_t afterTheFirst = tag.commands->writes().size();
    tag.service->eraseNDEF();

    EXPECT_EQ(1u, afterTheFirst);
    EXPECT_EQ(afterTheFirst, tag.commands->writes().size());
}

TEST(NfcTag2CapabilityContainer, EraseNdefOfAnEmptyMessageWritesNothing)
{
    Tag tag = makeTag(NTAG215_CC, 126, {0x03, 0x00, 0xFE, 0x00});

    tag.service->eraseNDEF();

    EXPECT_TRUE(tag.commands->writes().empty());
}

TEST(NfcTag2CapabilityContainer, EraseNdefWritesNothingWhenOnlyControlTlvsFillTheArea)
{
    // 0x01 = 8 bytes of data area: a Lock Control TLV and three NULL TLVs fill it. There
    // is no room for a message, and the bytes behind the area are not ours.
    Tag tag = makeTag({0xE1, 0x10, 0x01, 0x00}, 126,
                      {0x01, 0x03, 0xA0, 0x10, 0x44, 0x00, 0x00, 0x00});

    tag.service->eraseNDEF();

    EXPECT_TRUE(tag.commands->writes().empty());
}

TEST(NfcTag2CapabilityContainer, EraseNdefOfATagWithoutNdefWritesNothing)
{
    Tag tag = makeTag({0x00, 0x00, 0x00, 0x00}, 16);

    tag.service->eraseNDEF();

    EXPECT_TRUE(tag.commands->writes().empty());
}

namespace
{

/// A message of exactly this many bytes: one MIME record whose payload makes up the rest.
std::shared_ptr<NdefMessage> mimeMessageOfSize(size_t size)
{
    for (size_t payload = size; payload > 0; --payload)
    {
        auto message = std::make_shared<NdefMessage>();
        message->addMimeMediaRecord("a/b", ByteVector(payload, 0x5A));
        if (message->encode().size() == size)
        {
            return message;
        }
    }
    return nullptr;
}

/// The TLV that is expected on the tag. The length field is written here, by hand: one
/// byte up to 254, 0xFF and two bytes (big endian) from 255 on.
ByteVector expectedTlv(const ByteVector &message)
{
    ByteVector tlv = {0x03};
    if (message.size() < 255)
    {
        tlv.push_back(static_cast<unsigned char>(message.size()));
    }
    else
    {
        tlv.push_back(0xFF);
        tlv.push_back(static_cast<unsigned char>(message.size() >> 8));
        tlv.push_back(static_cast<unsigned char>(message.size() & 0xFF));
    }
    tlv.insert(tlv.end(), message.begin(), message.end());
    tlv.push_back(0xFE);
    return tlv;
}

ByteVector dataArea(const Tag &tag, size_t size)
{
    return ByteVector(tag.commands->memory().begin() + 16,
                      tag.commands->memory().begin() + 16 + static_cast<std::ptrdiff_t>(size));
}

} // namespace

class NfcTag2LongMessage : public ::testing::TestWithParam<size_t>
{
};

// A message of 255 bytes or more needs the three byte TLV length. The old code wrote the
// low byte only (255 bytes gave `03 FF`, which is the marker of the long form, and 256
// bytes gave `03 00`), and could not read a long message at all.
TEST_P(NfcTag2LongMessage, IsWrittenWithTheRightLengthAndReadBackWhole)
{
    Tag tag = makeTag(NTAG215_CC, 126, {0x03, 0x04, 0xD8, 0x00, 0x00, 0x00, 0xFE});
    auto message = mimeMessageOfSize(GetParam());
    ASSERT_NE(nullptr, message);
    const ByteVector encoded  = message->encode();
    const ByteVector expected = expectedTlv(encoded);

    tag.service->writeNDEF(message);

    EXPECT_EQ(expected, dataArea(tag, expected.size()));
    auto back = tag.service->readNDEF();
    ASSERT_NE(nullptr, back);
    EXPECT_EQ(encoded, back->encode());
    EXPECT_EQ(NTAG215_CC, tag.page(3));
    EXPECT_EQ(0u, tag.commands->writesToPage(3));
}

// What a phone writes: the bytes are not made by the library.
TEST_P(NfcTag2LongMessage, IsReadFromATagThatAnotherProgramWrote)
{
    auto message = mimeMessageOfSize(GetParam());
    ASSERT_NE(nullptr, message);
    const ByteVector encoded = message->encode();
    Tag tag = makeTag(NTAG215_CC, 126, expectedTlv(encoded));

    auto back = tag.service->readNDEF();

    ASSERT_NE(nullptr, back);
    EXPECT_EQ(encoded, back->encode());
}

INSTANTIATE_TEST_SUITE_P(Sizes, NfcTag2LongMessage,
                         ::testing::Values(254u, 255u, 256u, 300u, 489u));

// The data area of an NTAG215 is 496 bytes (0x3E * 8). The TLV adds its tag, the three
// length bytes and the terminator.
TEST(NfcTag2LongMessageBounds, TheLargestMessageThatFitsIsWritten)
{
    Tag tag = makeTag(NTAG215_CC, 126, {0x03, 0x04, 0xD8, 0x00, 0x00, 0x00, 0xFE});
    auto message = mimeMessageOfSize(491);
    ASSERT_NE(nullptr, message);

    tag.service->writeNDEF(message);

    auto back = tag.service->readNDEF();
    ASSERT_NE(nullptr, back);
    EXPECT_EQ(message->encode(), back->encode());
}

TEST(NfcTag2LongMessageBounds, AMessageOneByteTooLongIsRefusedBeforeAnythingIsWritten)
{
    Tag tag = makeTag(NTAG215_CC, 126, {0x03, 0x04, 0xD8, 0x00, 0x00, 0x00, 0xFE});
    auto message = mimeMessageOfSize(492);
    ASSERT_NE(nullptr, message);

    EXPECT_THROW(tag.service->writeNDEF(message), LibLogicalAccessException);

    EXPECT_TRUE(tag.commands->writes().empty());
}

// The bytes of the long message behind the new terminator stay on the tag, and no reader
// looks at them.
TEST(NfcTag2LongMessageBounds, AShortMessageReplacesALongOne)
{
    Tag tag = makeTag(NTAG215_CC, 126, NdefMessage::NdefMessageToTLV(mimeMessageOfSize(400)));
    auto shortMessage = textMessage("hello");

    tag.service->writeNDEF(shortMessage);

    auto back = tag.service->readNDEF();
    ASSERT_NE(nullptr, back);
    EXPECT_EQ(shortMessage->encode(), back->encode());
}

TEST(NfcTag2LongMessageBounds, EraseNdefEmptiesALongMessage)
{
    Tag tag = makeTag(NTAG215_CC, 126, NdefMessage::NdefMessageToTLV(mimeMessageOfSize(300)));

    tag.service->eraseNDEF();

    const auto list = tag.service->readData();
    ASSERT_EQ(1u, list.size());
    EXPECT_TRUE(std::dynamic_pointer_cast<NdefMessage>(list[0])->getRecords().empty());
    EXPECT_EQ(NTAG215_CC, tag.page(3));
}

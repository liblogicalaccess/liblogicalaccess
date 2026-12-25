#include <gtest/gtest.h>

#include <memory>

#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/legicadvant/legicadvantchip.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimechip.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimelocation.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimememory.hpp>

using namespace logicalaccess;

namespace
{
ByteVector hex(const std::string &text)
{
    return BufferHelper::fromHexString(text);
}

void append(ByteVector &to, const ByteVector &from)
{
    to.insert(to.end(), from.begin(), from.end());
}

ByteVector segment(const ByteVector &uid, unsigned char flags, unsigned char wrp,
                   unsigned char control, const ByteVector &data)
{
    const size_t length = data.size() + 5;
    ByteVector header   = {static_cast<unsigned char>(length & 0xFF),
                         static_cast<unsigned char>(flags | (length >> 8)), wrp, control};
    ByteVector checked  = uid;
    append(checked, header);
    header.push_back(LegicPrimeMemory::calculateCRC(checked));
    append(header, data);
    return header;
}

/// A memory with the given header, whose content from the byte 22 is obfuscated.
ByteVector card(const ByteVector &uid, const std::string &header,
                const ByteVector &content, size_t size)
{
    ByteVector image = uid;
    image.push_back(LegicPrimeMemory::calculateCRC(uid));
    append(image, hex(header));
    image.resize(22, 0x00);
    append(image, content);
    image.resize(size, 0x00);
    for (size_t i = 22; i < size; ++i)
        image[i] ^= image[4];
    return image;
}

const ByteVector UID = {0x0B, 0xAD, 0xC0, 0xDE};
}

TEST(test_legicprime, crc)
{
    const std::string check = "123456789";
    ASSERT_EQ(0xC6, LegicPrimeMemory::calculateCRC(ByteVector(check.begin(), check.end())));
    // An example of the Proxmark3 documentation
    ASSERT_EQ(0x79, LegicPrimeMemory::calculateCRC(UID));
}

// The beginning of a badge, as published by the Proxmark3 project.
TEST(test_legicprime, published_badge)
{
    ByteVector image =
        hex("3E0000B60060EA9FFF000000110106800000EBA100000DC008002F7373737362626254");
    image.resize(256, 0x00);
    const LegicPrimeMemory memory(image);

    ASSERT_EQ(hex("3E0000B6"), memory.getUID());
    ASSERT_EQ(LegicPrimeMemory::TT_SEGMENTED, memory.getTokenType());
    ASSERT_EQ(60000, memory.getDCF());
    ASSERT_EQ(1u, memory.getSegments().size());
    const auto &badge = memory.getSegments()[0];
    ASSERT_TRUE(badge.valid);
    ASSERT_TRUE(badge.last);
    ASSERT_TRUE(badge.crcValid);
    ASSERT_FALSE(badge.readProtected);
    ASSERT_EQ(8, badge.wrp);
    ASSERT_EQ(27u, badge.address);
    ASSERT_EQ(hex("7373737362626254"), badge.data);
}

TEST(test_legicprime, segments)
{
    ByteVector content = segment(UID, 0x40, 6, 0xC0, hex("5BADC0DE0102AABB"));
    append(content, segment(UID, 0x00, 0, 0x00, hex("FFFF")));
    append(content, segment(UID, 0xC0, 2, 0x20, ByteVector(300, 0x42)));
    const LegicPrimeMemory memory(card(UID, "60EA9FFF", content, 1024));

    const auto &segments = memory.getSegments();
    ASSERT_EQ(3u, segments.size());
    ASSERT_EQ(hex("5BADC0DE0102AABB"), segments[0].data);
    ASSERT_EQ(hex("5BADC0DE"), segments[0].getStamp());
    ASSERT_TRUE(segments[0].readProtected);
    ASSERT_FALSE(segments[0].last);
    ASSERT_FALSE(segments[1].valid);
    ASSERT_EQ(ByteVector(300, 0x42), segments[2].data);
    ASSERT_TRUE(segments[2].last);
    for (const auto &item : segments)
        ASSERT_TRUE(item.crcValid);
}

TEST(test_legicprime, unsegmented)
{
    const LegicPrimeMemory memory(
        card(UID, "1027245BADC0DE", hex("010203"), 256));
    ASSERT_EQ(LegicPrimeMemory::TT_UNSEGMENTED, memory.getTokenType());
    ASSERT_EQ(1u, memory.getSegments().size());
    const auto &data = memory.getSegments()[0];
    ASSERT_EQ(248u, data.data.size());
    ASSERT_EQ(2, data.wrc);
    ASSERT_EQ(4, data.wrp);
    ASSERT_EQ(hex("5BAD"), data.getStamp());
    ASSERT_EQ(hex("010203"), ByteVector(data.data.begin() + 14, data.data.begin() + 17));
}

TEST(test_legicprime, without_segments)
{
    const LegicPrimeMemory empty(card(UID, "FFFF", {}, 256));
    ASSERT_EQ(LegicPrimeMemory::TT_NEW, empty.getTokenType());
    ASSERT_TRUE(empty.getSegments().empty());

    const LegicPrimeMemory master(card(UID, "2FF804", {}, 256));
    ASSERT_EQ(LegicPrimeMemory::TT_MASTER, master.getTokenType());
    ASSERT_TRUE(master.getSegments().empty());

    const LegicPrimeMemory tooSmall(card(UID, "60EA9FFF", {}, 22));
    ASSERT_TRUE(tooSmall.getSegments().empty());
}

TEST(test_legicprime, bad_images)
{
    ASSERT_THROW(LegicPrimeMemory{ByteVector()}, std::invalid_argument);
    ASSERT_THROW(LegicPrimeMemory{ByteVector(100, 0x00)}, std::invalid_argument);

    auto image = card(UID, "60EA9FFF", {}, 256);
    // The length of the segment is zero: this must not loop.
    ASSERT_THROW(LegicPrimeMemory{image}, LibLogicalAccessException);
    image[4] ^= 0x01;
    ASSERT_THROW(LegicPrimeMemory{image}, LibLogicalAccessException);

    // Longer than the card
    ASSERT_THROW(LegicPrimeMemory(card(UID, "60EA9FFF", hex("FFCF0000"), 256)),
                 LibLogicalAccessException);

    // No last segment, up to the end of the memory
    ByteVector content;
    for (int i = 0; i < 26; ++i)
        append(content, segment(UID, 0x40, 0, 0, hex("01020304")));
    ASSERT_EQ(234u, content.size());
    ASSERT_THROW(LegicPrimeMemory(card(UID, "60EA9FFF", content, 256)),
                 LibLogicalAccessException);

    // A wrong CRC is only reported.
    content = segment(UID, 0xC0, 0, 0, hex("01"));
    content[4] ^= 0xFF;
    ASSERT_FALSE(
        LegicPrimeMemory(card(UID, "60EA9FFF", content, 256)).getSegments()[0].crcValid);
}

TEST(test_legicprime, chip)
{
    LegicPrimeChip chip;
    ASSERT_TRUE(chip.getRootLocationNode()->getChildrens().empty());
    ASSERT_EQ(nullptr, chip.getMemory());

    ByteVector content = segment(UID, 0x40, 0, 0, hex("0102"));
    append(content, segment(UID, 0x00, 0, 0, hex("FFFF"))); // Deleted
    append(content, segment(UID, 0xC0, 0, 0, hex("030405")));
    chip.setMemoryImage(card(UID, "60EA9FFF", content, 256));

    ASSERT_EQ(UID, chip.getChipIdentifier());
    const auto nodes = chip.getRootLocationNode()->getChildrens();
    ASSERT_EQ(2u, nodes.size());
    ASSERT_EQ(3u, nodes[1]->getLength());
    const auto location =
        std::dynamic_pointer_cast<LegicPrimeLocation>(nodes[1]->getLocation());
    ASSERT_NE(nullptr, location);
    ASSERT_EQ(3u, location->segment);

    boost::property_tree::ptree tree;
    location->serialize(tree);
    LegicPrimeLocation copy;
    copy.unSerialize(tree.get_child(copy.getDefaultXmlNodeName()));
    ASSERT_TRUE(copy == *location);
}

TEST(test_legicadvant, chip)
{
    LegicAdvantChip chip;
    ASSERT_EQ("LegicAdvant", chip.getCardType());
    ASSERT_EQ("LegicAdvant", chip.getGenericCardType());
    ASSERT_EQ(nullptr, chip.getLegicCommands());
}

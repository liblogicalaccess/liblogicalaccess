/**
 * \file legicprimememory.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Prime memory decoder.
 */

#include <logicalaccess/plugins/cards/legicprime/legicprimememory.hpp>

#include <algorithm>
#include <stdexcept>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const size_t UID_LENGTH            = 4;
const size_t CRC_ADDRESS           = 4;
const size_t DCF_ADDRESS           = 5;
const size_t HEADER_ADDRESS        = 7;
const size_t UNSEGMENTED_ADDRESS   = 8;
const size_t SEGMENTS_ADDRESS      = 22;
const size_t SEGMENT_HEADER_LENGTH = 5;
const unsigned int MAX_SEGMENTS    = 127;
const uint16_t NEW_CARD_DCF        = 0xFFFF;
const uint16_t MAX_CARD_DCF        = 60000; // Above, this is a master token.
}

ByteVector LegicPrimeSegment::getStamp() const
{
    return ByteVector(data.begin(),
                      data.begin() + std::min<size_t>(wrc, data.size()));
}

LegicPrimeMemory::LegicPrimeMemory(const ByteVector &image)
    : d_dcf(0)
    , d_tokenType(TT_NEW)
    , d_size(image.size())
{
    EXCEPTION_ASSERT_WITH_LOG(d_size == 22 || d_size == 256 || d_size == 1024,
                              std::invalid_argument,
                              "A Legic Prime memory has 22, 256 or 1024 bytes.");

    d_uid.assign(image.begin(), image.begin() + UID_LENGTH);
    EXCEPTION_ASSERT_WITH_LOG(calculateCRC(d_uid) == image[CRC_ADDRESS],
                              LibLogicalAccessException,
                              "The CRC of the Legic Prime identifier is wrong.");

    d_dcf = static_cast<uint16_t>(image[DCF_ADDRESS] | (image[DCF_ADDRESS + 1] << 8));
    if (d_dcf == NEW_CARD_DCF)
        d_tokenType = TT_NEW;
    else if (d_dcf > MAX_CARD_DCF)
        d_tokenType = TT_MASTER;
    else if (image[HEADER_ADDRESS] == 0x9F && image[HEADER_ADDRESS + 1] == 0xFF)
        d_tokenType = TT_SEGMENTED;
    else
        d_tokenType = TT_UNSEGMENTED;

    if (d_size <= SEGMENTS_ADDRESS)
        return;

    if (d_tokenType == TT_SEGMENTED)
        readSegments(image);
    else if (d_tokenType == TT_UNSEGMENTED)
        readUnsegmented(image);
}

void LegicPrimeMemory::readUnsegmented(const ByteVector &image)
{
    const unsigned char header = image[HEADER_ADDRESS];

    LegicPrimeSegment segment;
    segment.index         = 1;
    segment.address       = UNSEGMENTED_ADDRESS;
    segment.valid         = true;
    segment.last          = true;
    segment.readProtected = (header & 0x80) != 0;
    segment.wrc           = (header >> 4) & 0x07;
    segment.wrp           = header & 0x0F;
    segment.crcValid      = true; // This header doesn't have a CRC.
    segment.data.assign(image.begin() + UNSEGMENTED_ADDRESS, image.end());
    // Only the payload area is obfuscated.
    for (size_t i = SEGMENTS_ADDRESS; i < image.size(); ++i)
        segment.data[i - UNSEGMENTED_ADDRESS] ^= image[CRC_ADDRESS];
    d_segments.push_back(segment);
}

void LegicPrimeMemory::readSegments(const ByteVector &image)
{
    const unsigned char mask = image[CRC_ADDRESS];
    size_t address           = SEGMENTS_ADDRESS;

    for (unsigned int index = 1; index <= MAX_SEGMENTS; ++index)
    {
        EXCEPTION_ASSERT_WITH_LOG(address + SEGMENT_HEADER_LENGTH <= image.size(),
                                  LibLogicalAccessException,
                                  "A Legic Prime segment header is out of the memory.");
        ByteVector header(image.begin() + address,
                          image.begin() + address + SEGMENT_HEADER_LENGTH);
        for (auto &byte : header)
            byte ^= mask;

        const size_t length = header[0] | ((header[1] & 0x0F) << 8);
        EXCEPTION_ASSERT_WITH_LOG(length >= SEGMENT_HEADER_LENGTH &&
                                      address + length <= image.size(),
                                  LibLogicalAccessException,
                                  "The length of a Legic Prime segment is wrong.");

        ByteVector checked = d_uid;
        checked.insert(checked.end(), header.begin(), header.begin() + 4);

        LegicPrimeSegment segment;
        segment.index         = index;
        segment.address       = address + SEGMENT_HEADER_LENGTH;
        segment.valid         = (header[1] & 0x40) != 0;
        segment.last          = (header[1] & 0x80) != 0;
        segment.wrp           = header[2];
        segment.wrc           = (header[3] >> 4) & 0x07;
        segment.readProtected = (header[3] & 0x80) != 0;
        segment.crcValid      = calculateCRC(checked) == header[4];
        segment.data.assign(image.begin() + segment.address,
                            image.begin() + address + length);
        for (auto &byte : segment.data)
            byte ^= mask;

        if (!segment.crcValid)
            LOG(LogLevel::WARNINGS) << "Wrong CRC for the Legic Prime segment " << index;

        d_segments.push_back(segment);
        if (segment.last)
            break;
        address += length;
    }
}

unsigned char LegicPrimeMemory::calculateCRC(const ByteVector &data)
{
    // CRC-8 with the polynomial 0x63, the bits of the result are reversed.
    unsigned char crc = 0x55;
    for (const auto byte : data)
    {
        crc ^= byte;
        for (int i = 0; i < 8; ++i)
            crc = static_cast<unsigned char>((crc & 1) ? (crc >> 1) ^ 0xC6 : crc >> 1);
    }

    unsigned char reversed = 0;
    for (int i = 0; i < 8; ++i)
    {
        if (crc & (1 << i))
            reversed |= static_cast<unsigned char>(0x80 >> i);
    }
    return reversed;
}
}

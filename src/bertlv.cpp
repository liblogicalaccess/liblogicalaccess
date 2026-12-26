/**
 * \file bertlv.cpp
 * \brief BER-TLV data, with tags of one or two bytes.
 */

#include <logicalaccess/bertlv.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace bertlv
{
namespace
{
/// Read the next byte.
unsigned char next(const ByteVector &data, size_t &offset)
{
    EXCEPTION_ASSERT_WITH_LOG(offset < data.size(), LibLogicalAccessException,
                              "Truncated TLV data.");
    return data[offset++];
}
}

std::vector<TLVData> parseTLV(const ByteVector &data)
{
    std::vector<TLVData> list;
    size_t offset = 0;
    while (offset < data.size())
    {
        const size_t begin = offset;
        TLVData item;
        item.tag = next(data, offset);
        if ((item.tag & 0x1F) == 0x1F)
        {
            const auto second = next(data, offset);
            EXCEPTION_ASSERT_WITH_LOG(!(second & 0x80), LibLogicalAccessException,
                                      "Unsupported tag in TLV data.");
            item.tag = static_cast<unsigned short>(item.tag << 8 | second);
        }

        size_t length = next(data, offset);
        if (length & 0x80)
        {
            const size_t count = length & 0x7F;
            EXCEPTION_ASSERT_WITH_LOG(count >= 1 && count <= 3, LibLogicalAccessException,
                                      "Unsupported length in TLV data.");
            length = 0;
            for (size_t i = 0; i < count; ++i)
                length = length << 8 | next(data, offset);
        }
        EXCEPTION_ASSERT_WITH_LOG(length <= data.size() - offset,
                                  LibLogicalAccessException, "Truncated TLV data.");

        const auto value = data.begin() + offset;
        item.value.assign(value, value + length);
        offset += length;
        item.encoded.assign(data.begin() + begin, data.begin() + offset);
        list.push_back(std::move(item));
    }
    return list;
}

const TLVData *findTLV(const std::vector<TLVData> &list, unsigned short tag)
{
    const auto it = std::find_if(list.begin(), list.end(),
                                 [tag](const TLVData &item) { return item.tag == tag; });
    return it == list.end() ? nullptr : &*it;
}

ByteVector encodeTLV(unsigned short tag, const ByteVector &value)
{
    ByteVector data;
    if (tag > 0xFF)
        data.push_back(static_cast<unsigned char>(tag >> 8));
    data.push_back(static_cast<unsigned char>(tag));
    const size_t length = value.size();
    EXCEPTION_ASSERT_WITH_LOG(length <= 0xFFFFFF, LibLogicalAccessException,
                              "Too long TLV data.");
    if (length > 0xFFFF)
    {
        data.push_back(0x83);
        data.push_back(static_cast<unsigned char>(length >> 16));
        data.push_back(static_cast<unsigned char>(length >> 8));
    }
    else if (length > 0xFF)
    {
        data.push_back(0x82);
        data.push_back(static_cast<unsigned char>(length >> 8));
    }
    else if (length > 0x7F)
        data.push_back(0x81);
    data.push_back(static_cast<unsigned char>(length));
    data.insert(data.end(), value.begin(), value.end());
    return data;
}
}
}

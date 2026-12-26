/**
 * \file alirocbor.cpp
 * \brief CBOR data (RFC 8949) of the Aliro documents.
 */

#include <logicalaccess/plugins/cards/aliro/alirocbor.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <limits>

namespace logicalaccess
{
namespace
{
constexpr unsigned char UNSIGNED = 0;
constexpr unsigned char NEGATIVE = 1;
constexpr unsigned char BYTES    = 2;
constexpr unsigned char TEXT     = 3;
constexpr unsigned char ARRAY    = 4;
constexpr unsigned char MAP      = 5;
constexpr unsigned char TAG      = 6;
constexpr unsigned char SIMPLE   = 7;

constexpr uint64_t SIMPLE_FALSE = 20;
constexpr uint64_t SIMPLE_TRUE  = 21;
constexpr uint64_t SIMPLE_NULL  = 22;

constexpr unsigned int MAX_DEPTH = 16;

ByteVector encodeHead(unsigned char major, uint64_t number)
{
    const auto type = static_cast<unsigned char>(major << 5);
    if (number < 24)
        return {static_cast<unsigned char>(type | number)};
    // 1, 2, 4 or 8 bytes follow.
    unsigned int size = 1;
    unsigned char info = 24;
    while (size < 8 && (number >> (8 * size)) != 0)
    {
        size *= 2;
        ++info;
    }
    ByteVector data = {static_cast<unsigned char>(type | info)};
    for (unsigned int i = size; i > 0; --i)
        data.push_back(static_cast<unsigned char>(number >> (8 * (i - 1))));
    return data;
}

ByteVector join(ByteVector data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
    return data;
}
}

void CborValue::require(bool condition) const
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException,
                              "Unexpected type of data in the Aliro document.");
}

CborValue CborValue::decode(const ByteVector &data)
{
    size_t offset    = 0;
    const auto value = decode(data, offset, 0);
    EXCEPTION_ASSERT_WITH_LOG(offset == data.size(), LibLogicalAccessException,
                              "Unexpected data after a CBOR value.");
    return value;
}

CborValue CborValue::decode(const ByteVector &data, size_t &offset, unsigned int depth)
{
    const size_t begin = offset;
    const auto need    = [&data, &offset](uint64_t size) {
        EXCEPTION_ASSERT_WITH_LOG(size <= data.size() - offset, LibLogicalAccessException,
                                  "Truncated CBOR data.");
    };
    EXCEPTION_ASSERT_WITH_LOG(depth < MAX_DEPTH, LibLogicalAccessException,
                              "Too many levels of CBOR data.");
    need(1);

    CborValue value;
    value.major_             = data[offset] >> 5;
    const unsigned char info = data[offset] & 0x1F;
    ++offset;
    EXCEPTION_ASSERT_WITH_LOG(info < 28 && (value.major_ != SIMPLE || info < 24),
                              LibLogicalAccessException, "Unsupported CBOR data.");
    value.number_ = info;
    if (info >= 24)
    {
        const size_t size = static_cast<size_t>(1) << (info - 24);
        need(size);
        value.number_ = 0;
        for (size_t i = 0; i < size; ++i)
            value.number_ = value.number_ << 8 | data[offset++];
    }

    switch (value.major_)
    {
    case BYTES:
    case TEXT:
    {
        need(value.number_);
        const auto first = data.begin() + offset;
        value.bytes_.assign(first, first + static_cast<size_t>(value.number_));
        offset += static_cast<size_t>(value.number_);
        break;
    }
    case ARRAY:
        need(value.number_); // An item has one byte or more.
        for (uint64_t i = 0; i < value.number_; ++i)
            value.items_.push_back(decode(data, offset, depth + 1));
        break;
    case MAP:
        need(value.number_);
        for (uint64_t i = 0; i < value.number_; ++i)
        {
            auto key = decode(data, offset, depth + 1);
            for (const auto &item : value.map_)
                EXCEPTION_ASSERT_WITH_LOG(item.first.encoded_ != key.encoded_,
                                          LibLogicalAccessException,
                                          "A CBOR map has twice the same key.");
            auto content = decode(data, offset, depth + 1);
            value.map_.emplace_back(std::move(key), std::move(content));
        }
        break;
    case TAG: value.items_.push_back(decode(data, offset, depth + 1)); break;
    default: break;
    }
    value.encoded_.assign(data.begin() + begin, data.begin() + offset);
    return value;
}

bool CborValue::isMap() const
{
    return major_ == MAP;
}

bool CborValue::isArray() const
{
    return major_ == ARRAY;
}

bool CborValue::isBytes() const
{
    return major_ == BYTES;
}

bool CborValue::isNull() const
{
    return major_ == SIMPLE && number_ == SIMPLE_NULL;
}

int64_t CborValue::getInteger() const
{
    require((major_ == UNSIGNED || major_ == NEGATIVE) &&
            number_ <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)()));
    const auto number = static_cast<int64_t>(number_);
    return major_ == UNSIGNED ? number : -1 - number;
}

uint64_t CborValue::getUnsigned() const
{
    require(major_ == UNSIGNED);
    return number_;
}

bool CborValue::getBoolean() const
{
    require(major_ == SIMPLE && (number_ == SIMPLE_TRUE || number_ == SIMPLE_FALSE));
    return number_ == SIMPLE_TRUE;
}

const ByteVector &CborValue::getBytes() const
{
    require(major_ == BYTES);
    return bytes_;
}

std::string CborValue::getText() const
{
    require(major_ == TEXT);
    return std::string(bytes_.begin(), bytes_.end());
}

const std::vector<CborValue> &CborValue::getArray() const
{
    require(major_ == ARRAY);
    return items_;
}

const std::vector<std::pair<CborValue, CborValue>> &CborValue::getMap() const
{
    require(major_ == MAP);
    return map_;
}

const CborValue &CborValue::getTagged(uint64_t tag) const
{
    require(major_ == TAG && number_ == tag);
    return items_.front();
}

const CborValue *CborValue::find(const std::string &key) const
{
    const auto it = std::find_if(getMap().begin(), getMap().end(), [&key](const auto &item) {
        return item.first.major_ == TEXT && item.first.getText() == key;
    });
    return it == map_.end() ? nullptr : &it->second;
}

const CborValue *CborValue::find(int64_t key) const
{
    const auto it = std::find_if(getMap().begin(), getMap().end(), [key](const auto &item) {
        return (item.first.major_ == UNSIGNED || item.first.major_ == NEGATIVE) &&
               item.first.getInteger() == key;
    });
    return it == map_.end() ? nullptr : &it->second;
}

const CborValue &CborValue::get(const std::string &key) const
{
    const auto value = find(key);
    EXCEPTION_ASSERT_WITH_LOG(value, LibLogicalAccessException,
                              "The Aliro document has no field " + key + ".");
    return *value;
}

const CborValue &CborValue::get(int64_t key) const
{
    const auto value = find(key);
    EXCEPTION_ASSERT_WITH_LOG(value, LibLogicalAccessException,
                              "The Aliro document has no field " + std::to_string(key) + ".");
    return *value;
}

ByteVector CborValue::encodeUnsigned(uint64_t value)
{
    return encodeHead(UNSIGNED, value);
}

ByteVector CborValue::encodeBytes(const ByteVector &value)
{
    return join(encodeHead(BYTES, value.size()), value);
}

ByteVector CborValue::encodeText(const std::string &value)
{
    return join(encodeHead(TEXT, value.size()), ByteVector(value.begin(), value.end()));
}

ByteVector CborValue::encodeBoolean(bool value)
{
    return encodeHead(SIMPLE, value ? SIMPLE_TRUE : SIMPLE_FALSE);
}

ByteVector CborValue::encodeTag(uint64_t tag, const ByteVector &value)
{
    return join(encodeHead(TAG, tag), value);
}

ByteVector CborValue::encodeArray(const std::vector<ByteVector> &items)
{
    auto data = encodeHead(ARRAY, items.size());
    for (const auto &item : items)
        data = join(std::move(data), item);
    return data;
}

ByteVector CborValue::encodeMap(std::vector<std::pair<ByteVector, ByteVector>> items)
{
    std::sort(items.begin(), items.end());
    auto data = encodeHead(MAP, items.size());
    for (const auto &item : items)
        data = join(join(std::move(data), item.first), item.second);
    return data;
}
}

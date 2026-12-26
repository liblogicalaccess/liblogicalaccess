/**
 * \file zipreader.cpp
 * \brief Reading of small ZIP files.
 */

#include <logicalaccess/plugins/cards/globalplatform/zipreader.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <zlib.h>

#include <cstdint>

namespace logicalaccess
{
namespace globalplatform
{
namespace
{
constexpr uint32_t LOCAL_HEADER   = 0x04034B50;
constexpr uint32_t CENTRAL_HEADER = 0x02014B50;
constexpr uint32_t END_OF_CENTRAL = 0x06054B50;

constexpr size_t LOCAL_HEADER_SIZE   = 30;
constexpr size_t CENTRAL_HEADER_SIZE = 46;
constexpr size_t END_SIZE            = 22;
constexpr size_t MAX_COMMENT_SIZE    = 0xFFFF;

// Far more than what a card can contain.
constexpr size_t MAX_FILE_SIZE = 1024 * 1024;

constexpr unsigned int METHOD_STORED   = 0;
constexpr unsigned int METHOD_DEFLATED = 8;

void require(bool condition)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException,
                              "The file is not a ZIP file, or it is damaged.");
}

/// Reads little endian numbers.
class Reader
{
  public:
    explicit Reader(const ByteVector &data)
        : data_(data)
    {
    }

    uint32_t read(size_t offset, size_t size) const
    {
        checkRange(offset, size);
        uint32_t value = 0;
        for (size_t i = size; i-- > 0;)
            value = value << 8 | data_[offset + i];
        return value;
    }

    ByteVector bytes(size_t offset, size_t size) const
    {
        checkRange(offset, size);
        return ByteVector(data_.begin() + offset, data_.begin() + offset + size);
    }

    size_t findEnd() const
    {
        require(data_.size() >= END_SIZE);
        const size_t last = data_.size() - END_SIZE;
        for (size_t i = 0; i <= last && i <= MAX_COMMENT_SIZE; ++i)
        {
            const size_t offset = last - i;
            if (read(offset, 4) == END_OF_CENTRAL && read(offset + 20, 2) == i)
                return offset;
        }
        require(false);
        return 0;
    }

  private:
    void checkRange(size_t offset, size_t size) const
    {
        require(offset <= data_.size() && size <= data_.size() - offset);
    }

    const ByteVector &data_;
};

ByteVector inflateData(ByteVector compressed, size_t size)
{
    // A byte more, to see the data that are too long.
    ByteVector result(size + 1);
    z_stream stream{};
    // The data have no zlib header.
    require(inflateInit2(&stream, -MAX_WBITS) == Z_OK);
    stream.next_in   = compressed.data();
    stream.avail_in  = static_cast<uInt>(compressed.size());
    stream.next_out  = result.data();
    stream.avail_out = static_cast<uInt>(result.size());
    const int code   = inflate(&stream, Z_FINISH);
    const auto total = stream.total_out;
    inflateEnd(&stream);
    require(code == Z_STREAM_END && total == size);
    result.resize(size);
    return result;
}
}

std::map<std::string, ByteVector>
readZip(const ByteVector &content,
        const std::function<bool(const std::string &)> &isWanted)
{
    const Reader reader(content);
    const size_t end   = reader.findEnd();
    const size_t count = reader.read(end + 10, 2);
    size_t offset      = reader.read(end + 16, 4);

    std::map<std::string, ByteVector> files;
    for (size_t i = 0; i < count; ++i)
    {
        require(reader.read(offset, 4) == CENTRAL_HEADER);
        const auto flags          = reader.read(offset + 8, 2);
        const auto method         = reader.read(offset + 10, 2);
        const auto checksum       = reader.read(offset + 16, 4);
        const auto compressedSize = reader.read(offset + 20, 4);
        const auto size           = reader.read(offset + 24, 4);
        const auto nameSize       = reader.read(offset + 28, 2);
        const auto extraSize = reader.read(offset + 30, 2) + reader.read(offset + 32, 2);
        const auto localOffset = reader.read(offset + 42, 4);
        const auto nameBytes   = reader.bytes(offset + CENTRAL_HEADER_SIZE, nameSize);
        const std::string name(nameBytes.begin(), nameBytes.end());
        offset += CENTRAL_HEADER_SIZE + nameSize + extraSize;

        // Also for the other files: with a damaged name, a wanted file would be ignored.
        const size_t localHeader = localOffset;
        require(reader.read(localHeader, 4) == LOCAL_HEADER &&
                reader.read(localHeader + 26, 2) == nameSize &&
                reader.bytes(localHeader + LOCAL_HEADER_SIZE, nameSize) == nameBytes);
        if (!isWanted(name))
            continue;

        EXCEPTION_ASSERT_WITH_LOG(
            !(flags & 0x01) && (method == METHOD_STORED || method == METHOD_DEFLATED) &&
                size <= MAX_FILE_SIZE,
            LibLogicalAccessException, "This kind of ZIP file is not supported.");
        const size_t dataOffset =
            localHeader + LOCAL_HEADER_SIZE + nameSize + reader.read(localHeader + 28, 2);
        auto data = reader.bytes(dataOffset, compressedSize);
        if (method == METHOD_DEFLATED)
            data = inflateData(std::move(data), size);
        require(data.size() == size &&
                crc32(0, data.data(), static_cast<uInt>(data.size())) == checksum);
        require(files.emplace(name, std::move(data)).second);
    }
    return files;
}
}
}

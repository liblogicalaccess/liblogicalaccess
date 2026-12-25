
#ifndef LOGICALACCESS_BITSETSTREAM_HPP
#define LOGICALACCESS_BITSETSTREAM_HPP

#include <vector>
#include <stdint.h>
#include <iostream>

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
/**
 * \brief A growing sequence of bits, to build and read access control formats.
 * Bits are ordered from the most significant one of each byte: the position 0 is the
 * bit 7 of the first byte.
 */
class LLA_CORE_API BitsetStream
{
  public:
    BitsetStream();

    BitsetStream(unsigned char data, unsigned int byteSize);

    BitsetStream(unsigned long long bitsSize);

    ~BitsetStream();

    /**
     * \brief Append the 8 bits of a byte.
     */
    void append(unsigned char data);

    /**
     * \brief Append the bits of a byte, from readPosStart to the last one.
     */
    void append(unsigned char data, unsigned int readPosStart);

    /**
     * Append between 0 and 8 bit of data.
     * @param data Byte from where bits are read
     * @param readPosStart Offset (starting from left, high weight bits)
     * @param readLength Number of bits to read.
     */
    void append(unsigned char data, unsigned int readPosStart, unsigned int readLength);

    /**
     * \brief Append all the bits of another stream.
     */
    void concat(const BitsetStream &data);

    /**
     * \brief Append all the bits of a buffer.
     */
    void concat(const ByteVector &data);

    /**
     * \brief Append the bits of a buffer, from readPosStart to the last one.
     */
    void concat(const ByteVector &data, unsigned int readPosStart);

    /**
     * \brief Append readLength bits of a buffer, from readPosStart.
     */
    void concat(const ByteVector &data, unsigned int readPosStart,
                unsigned int readLength);

    /**
     * \brief Overwrite bits, without changing the size.
     * \param pos The first bit to overwrite.
     * \param data Where the new bits are read.
     * \param readPosStart The first bit to read in data.
     * \param readLength The number of bits.
     * \throw std::out_of_range if the bits are not all in the stream.
     */
    void writeAt(unsigned int pos, unsigned char data, unsigned int readPosStart = 0,
                 unsigned int readLength = 8);

    /**
     * \brief Overwrite bits, without changing the size. See the other overload.
     */
    void writeAt(unsigned int pos, ByteVector const &data, unsigned int readPosStart,
                 unsigned int readLength);

    /**
     * \brief Insert bits. The ones that follow are shifted.
     * \param pos The position of the first new bit.
     * \param data Where the new bits are read.
     * \param readPosStart The first bit to read in data.
     * \param readLength The number of bits.
     */
    void insert(unsigned int pos, unsigned char data, unsigned int readPosStart = 0,
                unsigned int readLength = 8);

    /**
     * \brief Insert bits. See the other overload.
     */
    void insert(unsigned int pos, ByteVector const &data, unsigned int readPosStart,
                unsigned int readLength);

    /**
     * \brief Get the bits as bytes. The last byte is completed with zeros.
     */
    ByteVector getData() const;

    /**
     * \brief The number of bytes used, including the last one if it is incomplete.
     */
    unsigned int getByteSize() const;

    unsigned int getBitSize() const;

    /**
     * \brief Get the bits as '0' and '1' characters.
     * \param begin The first bit.
     * \param end The last bit, included.
     */
    std::string toString(size_t begin, size_t end) const;

    std::string toString() const;

    /**
     * \brief Get the value of the bytes, the first one being the least significant.
     * \throw std::overflow_error if there are more than 4 bytes.
     */
    unsigned long toULong() const;

    /**
     * \brief Get the value of the bytes, the first one being the least significant.
     * \throw std::overflow_error if there are more than 8 bytes.
     */
    unsigned long long toULLong() const;

    /**
     * \brief Whether a bit is set.
     * \throw std::out_of_range if there is no such bit.
     */
    bool test(size_t index) const;

    bool none() const;

    bool any() const;

    bool all() const;

    void clear();

  private:
    ByteVector stream;

    unsigned int _pos;
};
}

#endif // LOGICALACCESS_BITSETSTREAM_HPP
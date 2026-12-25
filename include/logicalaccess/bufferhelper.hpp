/**
 * \file bufferhelper.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Buffer Helper class.
 */

#ifndef BUFFERHELPER_HPP
#define BUFFERHELPER_HPP

#include <stdint.h>
#include <vector>
#include <string>
#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
/**
 * \brief A buffer helper class.
 */
class LLA_CORE_API BufferHelper
{
  public:
    /**
     * \brief Encode to base64, with padding.
     */
    static std::string toBase64(const ByteVector &buf);

    /**
     * \brief Decode base64.
     * \throw std::invalid_argument if the size is not a multiple of 4.
     * \throw LibLogicalAccessException if there is an invalid character.
     */
    static ByteVector fromBase64(const std::string &b64str);

    /**
     * \brief Get the uppercase hexadecimal representation, without separator.
     */
    static std::string getHex(const ByteVector &buffer);

    /**
     * \brief Get the hexadecimal representation of the bytes of a string.
     */
    static std::string getHex(const std::string &buffer);

    /**
     * \brief Parse an hexadecimal string. Spaces are ignored.
     * \warning Invalid characters are not reported.
     */
    static ByteVector fromHexString(std::string hexString);

    /**
     * \brief Copy the bytes to a string, as they are.
     */
    static std::string getStdString(const ByteVector &buffer);

    /**
     * \brief Append 2 bytes, little endian.
     */
    static void setUShort(ByteVector &buffer, const unsigned short &value);

    /**
     * \brief Read 2 bytes, little endian.
     * \param buffer The buffer to read.
     * \param offset Where to read. It is advanced to the byte after the value.
     * \warning The size of the buffer is not checked. This applies to all the get functions that
     * take an offset.
     */
    static unsigned short getUShort(const ByteVector &buffer, size_t &offset);

    /**
     * \brief Append 4 bytes, little endian.
     */
    static void setInt32(ByteVector &buffer, const long &value);

    /**
     * \brief Read a signed value of 4 bytes, little endian. See getUShort().
     */
    static long getInt32(const ByteVector &buffer, size_t &offset);

    /**
     * \brief Read 4 bytes, little endian. See getUShort().
     */
    static unsigned long getUInt32(const ByteVector &buffer, size_t &offset);

    /**
     * \brief Append 4 bytes, little endian.
     */
    static void setUInt32(ByteVector &buffer, const unsigned long &value);

    /**
     * \brief Append 8 bytes, little endian.
     */
    static void setUInt64(ByteVector &buffer, const unsigned long long &value);

    /**
     * \brief Read 8 bytes, little endian. See getUShort().
     */
    static uint64_t getUInt64(const ByteVector &buffer, size_t &offset);

    /**
     * \brief Append 2 bytes, little endian.
     */
    static void setUInt16(ByteVector &buffer, const unsigned long &value);

    /**
     * \brief Read 2 bytes, little endian. See getUShort().
     */
    static unsigned long getUInt16(const ByteVector &buffer, size_t &offset);

    /**
     * \brief Append the characters, without length nor terminator.
     */
    static void setString(ByteVector &buffer, const std::string &value);

    /**
     * Check if the buffer contains either no byte, or only zeroed bytes
     */
    template <typename Buffer>
    static bool allZeroes(const Buffer &buf)
    {
        for (const auto &byte : buf)
        {
            if (byte)
                return false;
        }
        return true;
    }
};
}

#endif /* BUFFERHELPER_HPP */
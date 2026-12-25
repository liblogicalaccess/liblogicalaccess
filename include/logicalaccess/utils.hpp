#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/lla_core_api.hpp>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>

/**
 * Platform independent utils.
 */

namespace logicalaccess
{
/**
 * \brief Convert from the byte order of the computer to big endian.
 */
LLA_CORE_API uint32_t lla_htonl(uint32_t in);
/**
 * \brief Convert from the byte order of the computer to big endian.
 */
LLA_CORE_API uint16_t lla_htons(uint16_t in);

/**
 * This class provide a simple to get the elapsed time since
 * it's creation.
 *
 * The precision of the counter is milliseconds.
 */
class LLA_CORE_API ElapsedTimeCounter
{
  public:
    ElapsedTimeCounter();

    /**
     * Returns the elapsed number of milliseconds since the creation of
     * the ElapsedTimeCounter object.
     */
    size_t elapsed() const;

    /**
     * Returns the number of elapsed microseconds since the creation of the
     * ElapsedTimeCounter.
     */
    size_t elapsed_micro() const;

  private:
    using TimePoint = std::chrono::steady_clock::time_point;

    TimePoint creation_;
};

template <typename T>
struct GetBitSetSize;

template <size_t Len>
struct GetBitSetSize<std::bitset<Len>>
{
    enum
    {
        Length = Len
    };
};

/**
 * This helper is a workaround around a Swig issue with regard to
 * numerical operation in template argument list.
 */
template <size_t Val>
struct DoubleValue
{
    enum
    {
        Value = Val * 2
    };
};

/**
 * Convert a bitset to a byte vector.
 * If the bitset's length is not modulo 8, compile time error
 */
template <typename BitSet>
ByteVector bitsetToVector(const BitSet &in)
{
    static_assert(GetBitSetSize<BitSet>::Length % 8 == 0, "Cannot convert a bitset "
                                                          "whose length is not modulo 8");
    const size_t len = GetBitSetSize<BitSet>::Length / 8;
    ByteVector out(len);

    size_t count = 0;
    for (size_t i = 0; i < len; ++i)
    {
        uint8_t b = 0;
        for (int j = 0; j < 8; ++j)
        {
            b |= in[count] << (7 - j);
            count++;
        }
        out[i] = b;
    }
    return out;
}

/**
 * An helper class to perform Manchester encoding/decoding.
 *
 * See http://eleif.net/manchester.html for an online encoder.
 */
class LLA_CORE_API ManchesterEncoder
{
  public:
    /**
     * \brief The convention: which transition is a 1.
     */
    enum Type
    {
        G_E_THOMAS,
        IEEE_802
    };

    /**
     * Encode a bitset, returns a bitset twice as large.
     */
    template <typename BitSet>
    static std::bitset<DoubleValue<GetBitSetSize<BitSet>::Length>::Value>
    encode(const BitSet &in, Type t)
    {
        std::bitset<GetBitSetSize<BitSet>::Length * 2> out;

        for (size_t count = 0, read_count = 0; count < GetBitSetSize<BitSet>::Length * 2;
             read_count++)
        {
            if ((in[read_count] && t == IEEE_802) || (!in[read_count] && t == G_E_THOMAS))
            {
                out[count++] = 0;
                out[count++] = 1;
            }
            else
            {
                out[count++] = 1;
                out[count++] = 0;
            }
        }
        return out;
    }

    /**
     * \brief Encode a buffer, returns a buffer twice as large.
     */
    static ByteVector encode(const ByteVector &in, Type t);
    /**
     * \brief Decode a buffer, returns a buffer half as large.
     * \throw LibLogicalAccessException if the buffer is empty or if its size is odd.
     */
    static ByteVector decode(const ByteVector &in, Type t);
};

/**
 * \brief Set an environment variable of this process.
 * \param name The name of the variable.
 * \param value Its new value.
 * \param overwrite If 0, a variable that already exists is not changed.
 */
LLA_CORE_API int portable_setenv(const char *name, const char *value, int overwrite);
LLA_CORE_API std::string base64_encode(unsigned char const *, unsigned int len);
LLA_CORE_API std::string base64_decode(std::string const &s);
}

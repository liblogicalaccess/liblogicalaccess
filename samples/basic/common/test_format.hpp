#pragma once

/**
 * \file test_format.hpp
 * \brief Shared value formatting for the basic_* test suites.
 */

#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>

namespace basic_test
{

/** \brief 0x123456 (DESFire / DUOX application identifier, 3 bytes) */
inline std::string formatAid(std::uint32_t aid)
{
    std::ostringstream stream;
    stream << "0x" << std::uppercase << std::hex << std::setw(6) << std::setfill('0') << aid;
    return stream.str();
}

/** \brief 0xNN : width = number of hex digits */
inline std::string hexValue(unsigned int value, int width = 2)
{
    std::ostringstream stream;
    stream << "0x" << std::uppercase << std::hex << std::setw(width) << std::setfill('0') << value;
    return stream.str();
}

/** \brief Contiguous bytes as uppercase hex, optionally separated ("0A1B2C" or "0A 1B 2C") */
template <typename Container>
std::string toHex(const Container &data, const std::string &separator = "")
{
    std::ostringstream stream;
    stream << std::uppercase << std::hex << std::setfill('0');

    bool first = true;
    for (const auto byte : data)
    {
        if (!first)
            stream << separator;

        stream << std::setw(2) << static_cast<unsigned int>(static_cast<std::uint8_t>(byte));
        first = false;
    }

    return stream.str();
}

/** \brief Raw buffer as uppercase hex, optionally separated */
inline std::string toHex(const unsigned char *data, std::size_t size, const std::string &separator = "")
{
    std::ostringstream stream;
    stream << std::uppercase << std::hex << std::setfill('0');

    for (std::size_t i = 0; i < size; ++i)
    {
        if (i != 0)
            stream << separator;

        stream << std::setw(2) << static_cast<unsigned int>(data[i]);
    }

    return stream.str();
}

} // namespace basic_test

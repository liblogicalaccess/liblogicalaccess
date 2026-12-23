/**
 * \file cpsdata.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Data formats shared by the CPS card generations.
 */

#include <logicalaccess/plugins/cards/cps3/cpsdata.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>

#include <algorithm>

namespace logicalaccess
{
std::string parseCPSSerialNumber(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 12 && data[0] == 0x5A && data[1] == 0x0A,
                              LibLogicalAccessException, "Bad CPS serial number.");

    // BCD, padded with a last F.
    std::string digits = BufferHelper::getHex(ByteVector(data.begin() + 2, data.begin() + 12));
    const char padding = digits.back();
    digits.pop_back();
    EXCEPTION_ASSERT_WITH_LOG(
        (padding == 'F' || padding == 'f') &&
            std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }),
        LibLogicalAccessException, "Bad CPS serial number digits.");
    return digits;
}
}

/**
 * \file calypsoatr.cpp
 * \brief ATR of the Calypso cards and SAMs.
 */

#include <logicalaccess/plugins/cards/calypso/calypsoatr.hpp>

namespace logicalaccess
{
namespace calypso
{
ByteVector parseATR(const ByteVector &atr)
{
    // 80 5A, 10 bytes, 82 90 00. In some cards, the last two bytes are 92 00.
    constexpr size_t DATA_SIZE = 10;
    constexpr size_t SIZE      = 2 + DATA_SIZE + 3;
    for (size_t i = 1; i + SIZE <= atr.size(); ++i)
    {
        const auto end = i + 2 + DATA_SIZE;
        if (atr[i] == 0x80 && atr[i + 1] == 0x5A && atr[end] == 0x82 &&
            (atr[end + 1] == 0x90 || atr[end + 1] == 0x92) && atr[end + 2] == 0x00)
            return ByteVector(atr.begin() + i + 2, atr.begin() + end);
    }
    return {};
}

bool isSAM(const ByteVector &data)
{
    return data.size() > 1 && data[1] == 0x80;
}
}
}

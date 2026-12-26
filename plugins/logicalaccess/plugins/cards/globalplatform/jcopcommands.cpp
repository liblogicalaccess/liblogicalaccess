/**
 * \file jcopcommands.cpp
 * \brief Commands that only JCOP cards have.
 */

#include <logicalaccess/plugins/cards/globalplatform/jcopcommands.hpp>

#include <logicalaccess/bertlv.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
constexpr size_t PLATFORM_SIZE          = 16;
constexpr unsigned char TRANSPORT_STATE = 0x02;

constexpr size_t OLD_FUSE_OFFSET = 14;
constexpr size_t OLD_MASK_OFFSET = 8;
constexpr size_t OLD_MASK_SIZE   = 6;

/// Empty if it isn't a text.
std::string toText(ByteVector::const_iterator begin, ByteVector::const_iterator end)
{
    const bool isText =
        std::all_of(begin, end, [](unsigned char c) { return c >= 0x20 && c < 0x7F; });
    return isText ? std::string(begin, end) : "";
}
}

JCOPIdentification JCOPIdentification::fromData(const ByteVector &data)
{
    const auto outer       = bertlv::parseTLV(data);
    const auto proprietary = bertlv::findTLV(outer, 0xFE);
    const auto inner       = proprietary ? bertlv::parseTLV(proprietary->value) : outer;
    const auto card        = bertlv::findTLV(inner, 0xDF28);
    EXCEPTION_ASSERT_WITH_LOG(card, LibLogicalAccessException,
                              "Unexpected identification of the JCOP card.");

    const auto fields = bertlv::parseTLV(card->value);
    const auto read   = [&fields](unsigned short tag)
    {
        const auto item = bertlv::findTLV(fields, tag);
        return item ? item->value : ByteVector();
    };
    JCOPIdentification result;
    result.data          = data;
    result.configuration = read(0x01);
    result.patch         = read(0x02);
    result.platformBuild = read(0x03);
    result.rom           = read(0x08);
    const auto state     = read(0x07);
    result.isInitialized = state.empty() || !(state[0] & TRANSPORT_STATE);
    const auto size      = (std::min)(result.platformBuild.size(), PLATFORM_SIZE);
    result.platform =
        toText(result.platformBuild.begin(), result.platformBuild.begin() + size);
    return result;
}

JCOPIdentification JCOPIdentification::fromOldData(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() > OLD_FUSE_OFFSET, LibLogicalAccessException,
                              "Unexpected identification of the JCOP card.");
    JCOPIdentification result;
    result.data          = data;
    result.patch         = {data[1]};
    const auto mask      = data.begin() + OLD_MASK_OFFSET;
    result.platform      = toText(mask, mask + OLD_MASK_SIZE);
    result.isInitialized = data[OLD_FUSE_OFFSET] != 0x00;
    return result;
}
}

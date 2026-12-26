/**
 * \file alirotlv.hpp
 * \brief BER-TLV data of Aliro, with tags of one or two bytes.
 */

#ifndef LOGICALACCESS_ALIROTLV_HPP
#define LOGICALACCESS_ALIROTLV_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/aliro/lla_cards_aliro_api.hpp>

#include <vector>

namespace logicalaccess
{
namespace aliro
{
struct TLVData
{
    unsigned short tag = 0;
    ByteVector value;
    ByteVector encoded; /**< With its tag and its length */
};

/**
 * \brief Read consecutive data. Throws if they are malformed.
 */
LLA_CARDS_ALIRO_API std::vector<TLVData> parseTLV(const ByteVector &data);

/**
 * \brief Get the data with a tag, or nullptr.
 */
LLA_CARDS_ALIRO_API const TLVData *findTLV(const std::vector<TLVData> &list,
                                           unsigned short tag);

LLA_CARDS_ALIRO_API ByteVector encodeTLV(unsigned short tag, const ByteVector &value);
}
}

#endif /* LOGICALACCESS_ALIROTLV_HPP */

/**
 * \file bertlv.hpp
 * \brief BER-TLV data, with tags of one or two bytes.
 */

#ifndef LOGICALACCESS_BERTLV_HPP
#define LOGICALACCESS_BERTLV_HPP

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

#include <vector>

namespace logicalaccess
{
namespace bertlv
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
LLA_CORE_API std::vector<TLVData> parseTLV(const ByteVector &data);

/**
 * \brief Get the data with a tag, or nullptr.
 */
LLA_CORE_API const TLVData *findTLV(const std::vector<TLVData> &list, unsigned short tag);

LLA_CORE_API ByteVector encodeTLV(unsigned short tag, const ByteVector &value);
}
}

#endif /* LOGICALACCESS_BERTLV_HPP */

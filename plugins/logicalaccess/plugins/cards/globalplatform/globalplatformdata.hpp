/**
 * \file globalplatformdata.hpp
 * \brief Reading of the data of GlobalPlatform cards.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMDATA_HPP
#define LOGICALACCESS_GLOBALPLATFORMDATA_HPP

#include <logicalaccess/plugins/cards/globalplatform/globalplatformtypes.hpp>

namespace logicalaccess
{
namespace globalplatform
{
/**
 * \brief Read the version and the protocols of the "card data" (tag 66).
 */
LLA_CARDS_GLOBALPLATFORM_API void readCardData(const ByteVector &data,
                                               GlobalPlatformCardInfo &info);

/**
 * \brief Read the "key information template" (tag E0).
 */
LLA_CARDS_GLOBALPLATFORM_API std::vector<GlobalPlatformKeyInfo>
readKeyInformation(const ByteVector &data);

/**
 * \brief Read an answer of GET STATUS, and add its content to the entries.
 */
LLA_CARDS_GLOBALPLATFORM_API void readEntries(const ByteVector &data,
                                              std::vector<GlobalPlatformEntry> &entries);

/**
 * \brief Add an AID with its length. Throws if it doesn't have 5 to 16 bytes.
 */
LLA_CARDS_GLOBALPLATFORM_API void appendAID(ByteVector &data, const ByteVector &aid);

/**
 * \brief Add data with their length.
 */
LLA_CARDS_GLOBALPLATFORM_API void appendWithLength(ByteVector &data,
                                                   const ByteVector &value);
}
}

#endif /* LOGICALACCESS_GLOBALPLATFORMDATA_HPP */

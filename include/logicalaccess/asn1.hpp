#pragma once

#include <vector>
#include <string>
#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
/**
 * \brief ASN.1 encoding helpers.
 */
class LLA_CORE_API ASN1
{
  public:
    
	  /**
	   * \brief Encode an object identifier.
	   * \param oid The dotted notation, such as "1.2.840.10045.2.1".
	   * \return The value bytes only, without the tag and the length.
	   * \throw LibLogicalAccessException if there are fewer than two nodes.
	   */
	  static ByteVector encode_oid(const std::string &oid);

	  /**
	   * \brief Encode an object identifier from its nodes. See the other overload.
	   */
	  static ByteVector encode_oid(const std::vector<unsigned int> &oid);
};

} // namespace logicalaccess

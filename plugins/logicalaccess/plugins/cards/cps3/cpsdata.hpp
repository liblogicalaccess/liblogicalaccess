/**
 * \file cpsdata.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Data formats shared by the CPS card generations.
 */

#ifndef LOGICALACCESS_CPSDATA_HPP
#define LOGICALACCESS_CPSDATA_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/cps3/lla_cards_cps3_api.hpp>

#include <string>

namespace logicalaccess
{
/**
 * \brief Get the digits of a CPS serial number file (tag 5A).
 * \param data The file content.
 * \return The 19 digits: issuer (10), number (8) and Luhn key (1).
 */
LLA_CARDS_CPS3_API std::string parseCPSSerialNumber(const ByteVector &data);
}

#endif

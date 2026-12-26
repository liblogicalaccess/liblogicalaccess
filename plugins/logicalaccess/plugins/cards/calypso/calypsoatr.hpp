/**
 * \file calypsoatr.hpp
 * \brief ATR of the Calypso cards and SAMs.
 */

#ifndef LOGICALACCESS_CALYPSOATR_HPP
#define LOGICALACCESS_CALYPSOATR_HPP

#include <logicalaccess/plugins/cards/calypso/lla_cards_calypso_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
namespace calypso
{
/**
 * \brief Where the serial number, of 4 bytes, is in the data of the ATR.
 */
constexpr size_t ATR_SERIAL = 6;

/**
 * \brief Get the data of the ATR of a Calypso card or SAM.
 * \return Platform, type, subtype, software issuer, version, revision and serial number. It
 * is empty if the ATR isn't one of these.
 */
LLA_CARDS_CALYPSO_API ByteVector parseATR(const ByteVector &atr);

/**
 * \brief Is it the ATR of a SAM?
 * \param data The data of the ATR, from parseATR().
 */
LLA_CARDS_CALYPSO_API bool isSAM(const ByteVector &data);
}
}

#endif /* LOGICALACCESS_CALYPSOATR_HPP */

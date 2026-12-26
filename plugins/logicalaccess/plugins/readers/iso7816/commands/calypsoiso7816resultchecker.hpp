/**
 * \file calypsoiso7816resultchecker.hpp
 * \brief Result checkers of the Calypso cards and SAMs.
 */

#ifndef LOGICALACCESS_CALYPSOISO7816RESULTCHECKER_HPP
#define LOGICALACCESS_CALYPSOISO7816RESULTCHECKER_HPP

#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>

namespace logicalaccess
{
/**
 * \brief The errors of a Calypso card.
 */
class LLA_READERS_ISO7816_API CalypsoISO7816ResultChecker : public ISO7816ResultChecker
{
  public:
    CalypsoISO7816ResultChecker();
};

/**
 * \brief The errors of a Calypso SAM.
 */
class LLA_READERS_ISO7816_API CalypsoSAMISO7816ResultChecker : public ISO7816ResultChecker
{
  public:
    CalypsoSAMISO7816ResultChecker();
};
}

#endif /* LOGICALACCESS_CALYPSOISO7816RESULTCHECKER_HPP */

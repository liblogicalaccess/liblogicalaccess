/**
 * \file duoxiso7816resultchecker.hpp
 * \brief DUOX ISO 7816 result checker.
 */

#ifndef LOGICALACCESS_DUOXISO7816RESULTCHECKER_HPP
#define LOGICALACCESS_DUOXISO7816RESULTCHECKER_HPP

#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>

namespace logicalaccess
{
/**
 * \brief The DUOX ISO 7816 result checker.
 *
 * DUOX answers with the DESFire status words, so it inherits every DESFire check.
 * DUOX-specific status words are to be added in the constructor.
 */
class LLA_READERS_ISO7816_API DUOXISO7816ResultChecker : public DESFireISO7816ResultChecker
{
  public:
    DUOXISO7816ResultChecker();

    ~DUOXISO7816ResultChecker() override = default;
};
}

#endif

/**
 * \file mifareultralightev1commands.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x commands.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1COMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1COMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightrawcommands.hpp>

namespace logicalaccess
{
/**
 * \brief The commands that Mifare Ultralight EV1 and NTAG21x add to Mifare Ultralight.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightEV1Commands
    : public MifareUltralightRawCommands
{
  public:
    /**
     * \brief Check that no write to a counter was interrupted (CHECK_TEARING_EVENT).
     * \param counter The counter number, from 0 to 2.
     * \return True if the counter is fine.
     */
    bool checkCounter(unsigned char counter);

    /**
     * \brief Get access to the pages protected by the password (PWD_AUTH).
     *
     * The card may be configured to block the access for good after a few wrong passwords.
     * \param password The password, 4 bytes.
     * \return The password acknowledge (PACK), 2 bytes. Compare it with the expected one.
     */
    ByteVector authenticatePassword(const ByteVector &password);

    /**
     * \brief Read the NXP originality signature (READ_SIG), 32 bytes. It isn't verified.
     */
    ByteVector readSignature();
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTEV1COMMANDS_HPP */

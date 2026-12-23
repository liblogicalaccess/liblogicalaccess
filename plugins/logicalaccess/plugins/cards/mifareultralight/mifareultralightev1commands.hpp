/**
 * \file mifareultralightev1commands.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x commands.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1COMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1COMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/lla_cards_mifareultralight_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

#include <cstdint>

namespace logicalaccess
{
/**
 * \brief The answer to GET_VERSION (Ultralight EV1, NTAG21x).
 */
struct MifareUltralightVersion
{
    unsigned char vendor         = 0;
    unsigned char productType    = 0; /**< \brief 3: Mifare Ultralight, 4: NTAG. */
    unsigned char productSubtype = 0;
    unsigned char majorVersion   = 0;
    unsigned char minorVersion   = 0;
    unsigned char storageSize    = 0;
    unsigned char protocolType   = 0;
};

/**
 * \brief The commands that Mifare Ultralight EV1 and NTAG21x add to Mifare Ultralight.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightEV1Commands
{
  public:
    virtual ~MifareUltralightEV1Commands() = default;

    /**
     * \brief Send a command to the card without any change.
     * \param data The command and its parameters, without CRC.
     * \return The answer of the card, without CRC.
     */
    virtual ByteVector sendRawCommand(const ByteVector &data) = 0;

    /**
     * \brief Get the product version (GET_VERSION).
     */
    MifareUltralightVersion getVersion();

    /**
     * \brief Read several pages at once (FAST_READ).
     * \param start_page The first page.
     * \param stop_page The last page, included.
     */
    ByteVector fastRead(int start_page, int stop_page);

    /**
     * \brief Read a one-way counter (READ_CNT).
     * \param counter The counter number, from 0 to 2.
     */
    uint32_t readCounter(unsigned char counter);

    /**
     * \brief Increment a one-way counter (INCR_CNT). This can't be undone.
     * \param counter The counter number, from 0 to 2.
     * \param value The value to add, 24 bits.
     */
    void incrementCounter(unsigned char counter, uint32_t value);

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

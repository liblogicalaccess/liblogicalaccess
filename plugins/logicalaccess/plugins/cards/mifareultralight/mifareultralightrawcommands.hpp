/**
 * \file mifareultralightrawcommands.hpp
 * \brief Commands that the Mifare Ultralight cards after Ultralight C have in common.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTRAWCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTRAWCOMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/lla_cards_mifareultralight_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

#include <cstdint>

namespace logicalaccess
{
/**
 * \brief The answer to GET_VERSION (Ultralight EV1, Ultralight AES, NTAG21x).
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
 * \brief The commands that Mifare Ultralight EV1, Mifare Ultralight AES and NTAG21x add to
 * Mifare Ultralight. The reader must be able to pass raw commands to the card.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightRawCommands
{
  public:
    virtual ~MifareUltralightRawCommands() = default;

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

  protected:
    /**
     * \brief Send a command and get the answer to it, with the protection of the current
     * session if the card has one.
     */
    virtual ByteVector exchange(const ByteVector &data)
    {
        return sendRawCommand(data);
    }

    /**
     * \brief Send a command that the card only acknowledges.
     * \param data The command and its parameters.
     * \param error What to report if the card refuses it.
     */
    void exchangeForAck(const ByteVector &data, const char *error);

    static void checkCounterNumber(unsigned char counter);

    static void checkAnswerSize(const ByteVector &answer, size_t expected);
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTRAWCOMMANDS_HPP */

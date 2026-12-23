/**
 * \file mifareultralightcommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight commands.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTCOMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightlocation.hpp>
#include <logicalaccess/cards/commands.hpp>

namespace logicalaccess
{
#define CMD_MIFAREULTRALIGHT "MifareUltralight"

class MifareUltralightChip;

/**
 * \brief The Mifare Ultralight commands class.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightCommands : public Commands
{
  public:
    MifareUltralightCommands()
        : Commands(CMD_MIFAREULTRALIGHT)
    {
    }

    explicit MifareUltralightCommands(std::string ct)
        : Commands(ct)
    {
    }

    /**
     * \brief Read several pages.
     * \param start_page The start page number, from 0 to stop_page.
     * \param stop_page The stop page number, from start_page to 15.
     * \param buf The buffer to fill with the data.
     * \param buflen The length of buf. Must be at least (stop_page - start_page + 1) * 4
     * bytes long.
     * \return The number of bytes red, or a negative value on error.
     */
    virtual ByteVector readPages(int start_page, int stop_page);

    /**
     * \brief Write several pages.
     * \param start_page The start page number, from 0 to stop_page.
     * \param stop_page The stop page number, from start_page to 15.
     * \param buf The buffer to fill with the data.
     * \param buflen The length of buf. Must be at least (stop_page - start_page + 1) * 4
     * bytes long.
     * \return The number of bytes red, or a negative value on error.
     */
    virtual void writePages(int start_page, int stop_page, const ByteVector &buf);

    /**
     * \brief Set a page as read-only. This can't be undone.
     *
     * From page 16, the card can only lock groups of pages: 2 pages on Mifare
     * Ultralight EV1, NTAG212 and NTAG213, 4 on Ultralight C, 16 on NTAG215 and NTAG216.
     *
     * \param page The page to lock.
     */
    virtual void lockPage(int page);

    /**
     * \brief Read a whole page.
     * \param sector The page number, from 0 to 15.
     * \param buf A buffer to fill with the data of the page.
     * \param buflen The length of buffer. Must be at least 4 bytes long or the call will
     * fail.
     * \return The number of bytes red, or a negative value on error.
     */
    virtual ByteVector readPage(int page) = 0;

    /**
     * \brief Write a whole page.
     * \param sector The page number, from 0 to 15.
     * \param buf A buffer to from which to copy the data.
     * \param buflen The length of buffer. Must be at least 4 bytes long or the call will
     * fail.
     * \return The number of bytes written, or a negative value on error.
     */
    virtual void writePage(int page, const ByteVector &buf) = 0;

  protected:
    virtual std::shared_ptr<MifareUltralightChip> getMifareUltralightChip();
};
}

#endif
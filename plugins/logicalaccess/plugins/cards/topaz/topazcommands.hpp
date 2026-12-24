/**
 * \file topazcommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Topaz commands.
 */

#ifndef LOGICALACCESS_TOPAZCOMMANDS_HPP
#define LOGICALACCESS_TOPAZCOMMANDS_HPP

#include <logicalaccess/plugins/cards/topaz/lla_cards_topaz_api.hpp>
#include <logicalaccess/plugins/cards/topaz/topazaccessinfo.hpp>
#include <logicalaccess/plugins/cards/topaz/topazlocation.hpp>
#include <logicalaccess/cards/commands.hpp>

namespace logicalaccess
{
#define CMD_TOPAZ "Topaz"

class TopazChip;

/**
 * \brief The Topaz commands class.
 */
class LLA_CARDS_TOPAZ_API TopazCommands : public Commands
{
  public:
    TopazCommands()
        : Commands(CMD_TOPAZ)
    {
    }

    explicit TopazCommands(std::string ct)
        : Commands(ct)
    {
    }

    /**
     * \brief Read several pages.
     * \param start_page The first page number.
     * \param stop_page The last page number, included.
     * \return The data, 8 bytes per page.
     */
    virtual ByteVector readPages(int start_page, int stop_page);

    /**
     * \brief Write several pages.
     * \param start_page The first page number.
     * \param stop_page The last page number, included.
     * \param buf The data, 8 bytes per page.
     */
    virtual void writePages(int start_page, int stop_page, const ByteVector &buf);

    /**
     * \brief Set a page as read-only. Can't be undone.
     * \param page The page to lock, 1 to 12. The lock bits of the pages after 15 aren't
     * supported.
     */
    virtual void lockPage(int page);

    /**
     * \brief Read a whole page.
     * \param page The page number.
     * \return The 8 bytes of the page.
     */
    virtual ByteVector readPage(int page) = 0;

    /**
     * \brief Write a whole page.
     * \param page The page number.
     * \param buf The data, 8 bytes at most.
     */
    virtual void writePage(int page, const ByteVector &buf) = 0;

    /**
     * \brief Read the header (HR0 and HR1) that tells the type of the card.
     * \return The two bytes, or nothing if the reader can't read them.
     */
    virtual ByteVector readHeader();

    /**
     * \brief Get if the reader can access the pages after 14, that need other commands.
     */
    virtual bool supportsDynamicMemory() const;

    /**
     * \brief Set bits of a byte of the pages 0 to 14, without erasing it: no bit is
     * cleared. Throw if the reader can't do it.
     */
    virtual void writeByteNoErase(unsigned char address, unsigned char value);

  protected:
    std::shared_ptr<TopazChip> getTopazChip() const;

    /** \brief Throw if the data to write doesn't fit in a page. */
    static void checkPageData(const ByteVector &buf);

    /** \brief Throw if the byte the card returned isn't the one written. */
    static void checkWrittenByte(const ByteVector &answer, unsigned char value);
};
}

#endif

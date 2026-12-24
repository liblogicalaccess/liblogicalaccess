/**
* \file topazacsacrcommands.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz ACS ACR PC/SC card.
*/

#ifndef LOGICALACCESS_TOPAZACSACRCOMMANDS_HPP
#define LOGICALACCESS_TOPAZACSACRCOMMANDS_HPP

#include <logicalaccess/plugins/cards/topaz/topazcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_TOPAZACSACR "TopazACSACR"

/**
* \brief The Topaz commands class for ACS ACR PCSC reader.
*/
class LLA_READERS_PCSC_API TopazACSACRCommands : public TopazCommands
{
  public:
    /**
    * \brief Constructor.
    */
    TopazACSACRCommands();

    explicit TopazACSACRCommands(std::string);

    /**
    * \brief Destructor.
    */
    virtual ~TopazACSACRCommands();

    /**
    * \brief Get the PC/SC reader/card adapter.
    * \return The PC/SC reader/card adapter.
    */
    std::shared_ptr<PCSCReaderCardAdapter> getPCSCReaderCardAdapter() const
    {
        return std::dynamic_pointer_cast<PCSCReaderCardAdapter>(getReaderCardAdapter());
    }

    /**
    * \brief Read a whole page.
    * \param page The page number.
    * \return The 8 bytes of the page.
    */
    ByteVector readPage(int page) override;

    /**
    * \brief Write a whole page.
    * \param page The page number.
    * \param buf The data, 8 bytes at most.
    */
    void writePage(int page, const ByteVector &buf) override;

    /** \brief Read the header (HR0 and HR1) that tells the type of the card. */
    ByteVector readHeader() override;

    /** \brief The NFC chip of these readers only knows the commands of the pages 0 to 14. */
    bool supportsDynamicMemory() const override;

    /** \brief Set bits of a byte of the pages 0 to 14, without erasing it. */
    void writeByteNoErase(unsigned char address, unsigned char value) override;

  private:
    /** \brief Send a command to the card, and get its answer. */
    ByteVector exchange(const ByteVector &command);

    /** \brief Get the address of the first byte of a page. */
    static unsigned char address(int page);
};
}

#endif /* LOGICALACCESS_TOPAZACSACRCOMMANDS_HPP */

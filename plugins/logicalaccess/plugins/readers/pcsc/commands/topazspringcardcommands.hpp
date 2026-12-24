/**
* \file topazspringcardcommands.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz commands for SpringCard readers.
*/

#ifndef LOGICALACCESS_TOPAZSPRINGCARDCOMMANDS_HPP
#define LOGICALACCESS_TOPAZSPRINGCARDCOMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/topazpcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_TOPAZSPRINGCARD "TopazSpringCard"
/**
* \brief The Topaz commands class for SpringCard readers.
*/
class LLA_READERS_PCSC_API TopazSpringCardCommands : public TopazPCSCCommands
{
  public:
    /**
    * \brief Constructor.
    */
    TopazSpringCardCommands();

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

    /** \brief Set bits of a byte of the pages 0 to 14, without erasing it. */
    void writeByteNoErase(unsigned char address, unsigned char value) override;
};
}

#endif /* LOGICALACCESS_TOPAZSPRINGCARDCOMMANDS_HPP */

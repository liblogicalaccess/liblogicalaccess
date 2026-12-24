/**
* \file topazscmcommands.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz SCM PC/SC card.
*/

#ifndef LOGICALACCESS_TOPAZSCMCOMMANDS_HPP
#define LOGICALACCESS_TOPAZSCMCOMMANDS_HPP

#include <logicalaccess/plugins/cards/topaz/topazcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_TOPAZSCM "TopazSCM"
/**
* \brief The Topaz commands class for SCM PCSC reader.
*/
class LLA_READERS_PCSC_API TopazSCMCommands : public TopazCommands
{
  public:
    /**
    * \brief Constructor.
    */
    TopazSCMCommands();

    explicit TopazSCMCommands(std::string);

    /**
    * \brief Destructor.
    */
    virtual ~TopazSCMCommands();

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

    /** \brief Set bits of a byte of the pages 0 to 14, without erasing it. */
    void writeByteNoErase(unsigned char address, unsigned char value) override;

  private:
    /** \brief Send a PAPDU_NFC_TYPE1_TAG command. */
    ByteVector exchange(unsigned char command, unsigned char address,
                        const ByteVector &data = {});
};
}

#endif /* LOGICALACCESS_TOPAZSCMCOMMANDS_HPP */

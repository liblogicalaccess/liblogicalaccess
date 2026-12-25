/**
 * \file mifareultralightpcsccommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight pcsc card.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTPCSCCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTPCSCCOMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_MIFAREULTRALIGHTPCSC "MifareUltralightPCSC"

/**
 * \brief The Mifare Ultralight commands class for PCSC reader.
 */
class LLA_READERS_PCSC_API MifareUltralightPCSCCommands : public MifareUltralightCommands
{
  public:
    /**
     * \brief Constructor.
     */
    MifareUltralightPCSCCommands();

    explicit MifareUltralightPCSCCommands(std::string);

    /**
     * \brief Destructor.
     */
    virtual ~MifareUltralightPCSCCommands();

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
     * \param page The page number, from 0 to 15.
     * \return The data read.
     */
    ByteVector readPage(int page) override;

    /**
     * \brief Write a whole page.
     * \param page The page number, from 0 to 15.
     * \param buf A buffer to from which to copy the data.
     */
    void writePage(int page, const ByteVector &buf) override;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTPCSCCOMMANDS_HPP */
/**
* \file topazpcsccommands.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz pcsc card.
*/

#ifndef LOGICALACCESS_TOPAZPCSCCOMMANDS_HPP
#define LOGICALACCESS_TOPAZPCSCCOMMANDS_HPP

#include <logicalaccess/plugins/cards/topaz/topazcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_TOPAZPCSC "TopazPCSC"
/**
* \brief The Topaz commands class for PCSC reader.
*/
class LLA_READERS_PCSC_API TopazPCSCCommands : public TopazCommands
{
  public:
    /**
    * \brief Constructor.
    */
    TopazPCSCCommands();

    explicit TopazPCSCCommands(std::string);

    /**
    * \brief Destructor.
    */
    virtual ~TopazPCSCCommands();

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
};
}

#endif /* LOGICALACCESS_TOPAZPCSCCOMMANDS_HPP */

/**
 * \file cps3commands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 commands.
 */

#ifndef LOGICALACCESS_CPS3COMMANDS_HPP
#define LOGICALACCESS_CPS3COMMANDS_HPP

#include <logicalaccess/plugins/cards/cps3/cps3location.hpp>

#include <string>

namespace logicalaccess
{
#define CMD_CPS3 "CPS3"

/**
 * \brief The CPS3 commands class, for the IAS-ECC part of the card.
 */
class LLA_CARDS_CPS3_API CPS3Commands
{
  public:
    virtual ~CPS3Commands() = default;

    /**
     * \brief Read a transparent file.
     * \param directory The directory file identifier, CPS3_DF_MASTER for the root.
     * \param fileid The file identifier.
     * \param offset The offset of the first byte to read.
     * \param length The length to read, 0 for everything up to the end of the file.
     * \return The data.
     */
    virtual ByteVector readFile(unsigned short directory, unsigned short fileid,
                                size_t offset = 0, size_t length = 0) = 0;

    /**
     * \brief Get the serial number of the card, the identifier to use for enrollment.
     * \return The 19 digits.
     */
    std::string getSerialNumber();
};
}

#endif

/**
 * \file cps3iso7816commands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 ISO7816 commands.
 */

#ifndef LOGICALACCESS_CPS3ISO7816COMMANDS_HPP
#define LOGICALACCESS_CPS3ISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/cps3/cps3commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

#include <string>

namespace logicalaccess
{
#define CMD_CPS3ISO7816 "CPS3ISO7816"

/**
 * \brief The CPS3 ISO7816 commands class.
 */
class LLA_READERS_ISO7816_API CPS3ISO7816Commands : public ISO7816ISO7816Commands
#ifndef SWIG
                                                    ,
                                                    public CPS3Commands
#endif
{
  public:
    CPS3ISO7816Commands();

    explicit CPS3ISO7816Commands(std::string ct);

    ByteVector readFile(unsigned short directory, unsigned short fileid, size_t offset = 0,
                        size_t length = 0) override;

  private:
    /**
     * \brief Select a file of the current directory.
     * \return The size of the file.
     */
    size_t selectElementaryFile(unsigned short fileid);
};
}

#endif

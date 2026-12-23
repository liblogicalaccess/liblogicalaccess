/**
 * \file iso15693acsacrcommands.hpp
 * \brief ISO 15693 commands for ACS ACR readers.
 */

#ifndef LOGICALACCESS_ISO15693ACSACRCOMMANDS_HPP
#define LOGICALACCESS_ISO15693ACSACRCOMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693nativepcsccommands.hpp>

namespace logicalaccess
{
#define CMD_ISO15693ACSACR "ISO15693ACSACR"

/**
 * \brief The ISO 15693 commands for ACS ACR readers.
 */
class LLA_READERS_PCSC_API ISO15693ACSACRCommands : public ISO15693NativePCSCCommands
{
  public:
    ISO15693ACSACRCommands();

  protected:
    ISO7816Response sendFrame(const ByteVector &frame) override;
};
}

#endif

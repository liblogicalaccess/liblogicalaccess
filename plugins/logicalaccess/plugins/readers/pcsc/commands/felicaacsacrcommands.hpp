/**
 * \file felicaacsacrcommands.hpp
 * \brief FeliCa commands for ACS ACR readers.
 */

#ifndef LOGICALACCESS_FELICAACSACRCOMMANDS_HPP
#define LOGICALACCESS_FELICAACSACRCOMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/felicanativepcsccommands.hpp>

namespace logicalaccess
{
#define CMD_FELICAACSACR "FeliCaACSACR"

/**
 * \brief The FeliCa commands for ACS ACR readers. They send the card's own commands
 * through the Data Exchange command of the reader.
 */
class LLA_READERS_PCSC_API FeliCaACSACRCommands : public FeliCaNativePCSCCommands
{
  public:
    FeliCaACSACRCommands();

  protected:
    ByteVector sendFrame(const ByteVector &frame) override;
};
}

#endif /* LOGICALACCESS_FELICAACSACRCOMMANDS_HPP */

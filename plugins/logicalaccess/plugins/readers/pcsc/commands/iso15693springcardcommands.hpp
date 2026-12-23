/**
 * \file iso15693springcardcommands.hpp
 * \brief ISO 15693 commands for SpringCard readers.
 */

#ifndef LOGICALACCESS_ISO15693SPRINGCARDCOMMANDS_HPP
#define LOGICALACCESS_ISO15693SPRINGCARDCOMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693nativepcsccommands.hpp>

namespace logicalaccess
{
#define CMD_ISO15693SPRINGCARD "ISO15693SpringCard"

/**
 * \brief The ISO 15693 commands for SpringCard readers.
 */
class LLA_READERS_PCSC_API ISO15693SpringCardCommands : public ISO15693NativePCSCCommands
{
  public:
    ISO15693SpringCardCommands();

    /**
     * \brief Not possible: the reader needs the cards to answer.
     */
    void stayQuiet() override;

  protected:
    ISO7816Response sendFrame(const ByteVector &frame) override;
};
}

#endif

//
// Created by xaqq on 7/30/15.
//

#ifndef LIBLOGICALACCESS_MIFARE_ACR1222L_COMMANDS_HPP
#define LIBLOGICALACCESS_MIFARE_ACR1222L_COMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/mifarepcsccommands.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_MIFAREACR1222L "MifareACR1222"

class LLA_READERS_PCSC_API MifareACR1222LCommands : public MifarePCSCCommands
{
  public:
    MifareACR1222LCommands()
        : MifarePCSCCommands(CMD_MIFAREACR1222L)
    {
    }

    explicit MifareACR1222LCommands(std::string ct)
        : MifarePCSCCommands(ct)
    {
    }

    virtual ~MifareACR1222LCommands() = default;
    void increment(uint8_t blockno, uint32_t value) override;

    void decrement(uint8_t blockno, uint32_t value) override;

    /**
     * \brief Copy a value block with the Restore and Transfer commands of the card.
     */
    void copyValueBlock(uint8_t source, uint8_t target) override;
};
}

#endif // LIBLOGICALACCESS_MIFARE_ACR1222L_COMMANDS_HPP

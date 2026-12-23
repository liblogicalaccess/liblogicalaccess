/**
 * \file tagitcommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Tag-It commands.
 */

#include <logicalaccess/plugins/cards/tagit/tagitcommands.hpp>

namespace logicalaccess
{
bool TagItCommands::isLocked(std::shared_ptr<ISO15693Commands> cmd, unsigned char block)
{
    unsigned char status = cmd->getSecurityStatus(block);

    // Locked by the user (bit 1) or in the factory (bit 2)
    return ((status & 0x03) != 0);
}
}
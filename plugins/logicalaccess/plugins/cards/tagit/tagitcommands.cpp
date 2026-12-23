/**
 * \file tagitcommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Tag-It commands.
 */

#include <logicalaccess/plugins/cards/tagit/tagitcommands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const unsigned char MANUFACTURER_TI = 0x07;

ByteVector passwordBytes(uint32_t password)
{
    return {static_cast<unsigned char>(password), static_cast<unsigned char>(password >> 8),
            static_cast<unsigned char>(password >> 16),
            static_cast<unsigned char>(password >> 24)};
}
}

bool TagItCommands::isLocked(std::shared_ptr<ISO15693Commands> cmd, unsigned char block)
{
    unsigned char status = cmd->getSecurityStatus(block);

    // Locked by the user (bit 1) or in the factory (bit 2)
    return ((status & 0x03) != 0);
}

void TagItCommands::writeBlockWithPassword(std::shared_ptr<ISO15693Commands> cmd,
                                           unsigned char block, uint32_t password,
                                           const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == 4, std::invalid_argument,
                              "A block has 4 bytes.");
    ByteVector parameters = passwordBytes(password);
    parameters.push_back(block);
    parameters.insert(parameters.end(), data.begin(), data.end());
    cmd->sendCustomCommand(0xA5, MANUFACTURER_TI, parameters, true);
}

void TagItCommands::kill(std::shared_ptr<ISO15693Commands> cmd, uint32_t password)
{
    cmd->sendCustomCommand(0xA4, MANUFACTURER_TI, passwordBytes(password), true);
}
}
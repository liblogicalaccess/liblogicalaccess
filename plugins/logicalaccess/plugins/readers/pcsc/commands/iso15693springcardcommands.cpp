/**
 * \file iso15693springcardcommands.cpp
 * \brief ISO 15693 commands for SpringCard readers.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693springcardcommands.hpp>

#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
ISO15693SpringCardCommands::ISO15693SpringCardCommands()
    : ISO15693NativePCSCCommands(CMD_ISO15693SPRINGCARD)
{
}

void ISO15693SpringCardCommands::stayQuiet()
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "SpringCard readers don't support the quiet state.");
}

ISO7816Response ISO15693SpringCardCommands::sendFrame(const ByteVector &frame)
{
    // ENCAPSULATE, ISO 15693 frame with the UID. The timeout is 125 ms.
    return getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xFF, 0xFE, 0x04, 0x08, static_cast<unsigned char>(frame.size()), frame);
}
}

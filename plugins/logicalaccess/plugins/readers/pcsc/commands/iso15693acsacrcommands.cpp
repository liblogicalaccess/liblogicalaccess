/**
 * \file iso15693acsacrcommands.cpp
 * \brief ISO 15693 commands for ACS ACR readers.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693acsacrcommands.hpp>

namespace logicalaccess
{
ISO15693ACSACRCommands::ISO15693ACSACRCommands()
    : ISO15693NativePCSCCommands(CMD_ISO15693ACSACR)
{
}

ISO7816Response ISO15693ACSACRCommands::sendFrame(const ByteVector &frame)
{
    // ACR1552U manual, "Accessing ISO15693 Tags": pass through, the flags are in P2.
    const ByteVector data(frame.begin() + 1, frame.end());
    return getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xFF, 0xFB, 0x00, frame[0], static_cast<unsigned char>(data.size()), data);
}
}

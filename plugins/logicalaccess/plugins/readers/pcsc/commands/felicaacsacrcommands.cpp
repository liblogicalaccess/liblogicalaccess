/**
 * \file felicaacsacrcommands.cpp
 * \brief FeliCa commands for ACS ACR readers.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/felicaacsacrcommands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
FeliCaACSACRCommands::FeliCaACSACRCommands()
    : FeliCaNativePCSCCommands(CMD_FELICAACSACR)
{
}

ByteVector FeliCaACSACRCommands::sendFrame(const ByteVector &frame)
{
    // ACR122U API, "How to Access FeliCa Tags": Data Exchange.
    ByteVector data = {0xD4, 0x40, 0x01};
    data.insert(data.end(), frame.begin(), frame.end());
    EXCEPTION_ASSERT_WITH_LOG(data.size() <= 0xff, std::invalid_argument,
                              "Too much data for one command.");

    const ByteVector answer =
        getPCSCReaderCardAdapter()
            ->sendAPDUCommand(0xFF, 0x00, 0x00, 0x00,
                              static_cast<unsigned char>(data.size()), data)
            .getData();
    EXCEPTION_ASSERT_WITH_LOG(answer.size() >= 3 && answer[0] == 0xD5 &&
                                  answer[1] == 0x41,
                              LibLogicalAccessException, "Wrong Data Exchange answer.");
    EXCEPTION_ASSERT_WITH_LOG(answer[2] == 0x00, CardException,
                              "The card didn't answer to the command.");
    return ByteVector(answer.begin() + 3, answer.end());
}
}

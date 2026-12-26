/**
 * \file mifareultralightev1commands.cpp
 * \brief Mifare Ultralight EV1 and NTAG21x commands.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1commands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
bool MifareUltralightEV1Commands::checkCounter(unsigned char counter)
{
    checkCounterNumber(counter);
    const ByteVector answer = sendRawCommand({0x3E, counter});
    checkAnswerSize(answer, 1);
    return answer[0] == 0xBD;
}

ByteVector MifareUltralightEV1Commands::authenticatePassword(const ByteVector &password)
{
    EXCEPTION_ASSERT_WITH_LOG(password.size() == 4, std::invalid_argument,
                              "The password must be 4 bytes long.");
    ByteVector command = {0x1B};
    command.insert(command.end(), password.begin(), password.end());
    const ByteVector answer = sendRawCommand(command);
    checkAnswerSize(answer, 2);
    return answer;
}

ByteVector MifareUltralightEV1Commands::readSignature()
{
    const ByteVector answer = sendRawCommand({0x3C, 0x00});
    checkAnswerSize(answer, 32);
    return answer;
}
}

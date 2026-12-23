/**
 * \file mifareultralightev1commands.cpp
 * \brief Mifare Ultralight EV1 and NTAG21x commands.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1commands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
void checkCounterNumber(unsigned char counter)
{
    EXCEPTION_ASSERT_WITH_LOG(counter <= 2, std::invalid_argument,
                              "The counter number must be between 0 and 2.");
}

void checkAnswerSize(const ByteVector &answer, size_t expected)
{
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == expected, CardException,
                              "Unexpected answer from the card.");
}
}

MifareUltralightVersion MifareUltralightEV1Commands::getVersion()
{
    const ByteVector answer = sendRawCommand({0x60});
    checkAnswerSize(answer, 8);
    EXCEPTION_ASSERT_WITH_LOG(answer[0] == 0x00, CardException,
                              "Unexpected answer from the card.");

    MifareUltralightVersion version;
    version.vendor         = answer[1];
    version.productType    = answer[2];
    version.productSubtype = answer[3];
    version.majorVersion   = answer[4];
    version.minorVersion   = answer[5];
    version.storageSize    = answer[6];
    version.protocolType   = answer[7];
    return version;
}

ByteVector MifareUltralightEV1Commands::fastRead(int start_page, int stop_page)
{
    EXCEPTION_ASSERT_WITH_LOG(start_page >= 0 && start_page <= stop_page &&
                                  stop_page <= 0xff,
                              std::invalid_argument, "Wrong page range.");

    const ByteVector answer =
        sendRawCommand({0x3A, static_cast<unsigned char>(start_page),
                        static_cast<unsigned char>(stop_page)});
    checkAnswerSize(answer, static_cast<size_t>(stop_page - start_page + 1) * 4);
    return answer;
}

uint32_t MifareUltralightEV1Commands::readCounter(unsigned char counter)
{
    checkCounterNumber(counter);
    const ByteVector answer = sendRawCommand({0x39, counter});
    checkAnswerSize(answer, 3);
    return answer[0] | (answer[1] << 8) | (answer[2] << 16);
}

void MifareUltralightEV1Commands::incrementCounter(unsigned char counter, uint32_t value)
{
    checkCounterNumber(counter);
    EXCEPTION_ASSERT_WITH_LOG(value <= 0xffffff, std::invalid_argument,
                              "The counters have 24 bits.");

    // The fourth byte of the value is ignored by the card.
    const ByteVector answer =
        sendRawCommand({0xA5, counter, static_cast<unsigned char>(value & 0xff),
                        static_cast<unsigned char>((value >> 8) & 0xff),
                        static_cast<unsigned char>((value >> 16) & 0xff), 0x00});
    // The card answers with a 4-bit ACK (Ah). Not every reader returns it.
    EXCEPTION_ASSERT_WITH_LOG(answer.empty() ||
                                  (answer.size() == 1 && (answer[0] & 0x0f) == 0x0a),
                              CardException, "The card refused to increment the counter.");
}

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

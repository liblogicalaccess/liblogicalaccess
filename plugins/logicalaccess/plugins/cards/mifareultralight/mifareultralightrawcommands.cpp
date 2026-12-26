/**
 * \file mifareultralightrawcommands.cpp
 * \brief Commands that the Mifare Ultralight cards after Ultralight C have in common.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightrawcommands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
void MifareUltralightRawCommands::checkCounterNumber(unsigned char counter)
{
    EXCEPTION_ASSERT_WITH_LOG(counter <= 2, std::invalid_argument,
                              "The counter number must be between 0 and 2.");
}

void MifareUltralightRawCommands::checkAnswerSize(const ByteVector &answer, size_t expected)
{
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == expected, CardException,
                              "Unexpected answer from the card.");
}

void MifareUltralightRawCommands::exchangeForAck(const ByteVector &data, const char *error)
{
    const ByteVector answer = exchange(data);
    // The card answers with a 4-bit ACK (Ah). Not every reader returns it.
    EXCEPTION_ASSERT_WITH_LOG(answer.empty() ||
                                  (answer.size() == 1 && (answer[0] & 0x0f) == 0x0a),
                              CardException, error);
}

MifareUltralightVersion MifareUltralightRawCommands::getVersion()
{
    const ByteVector answer = exchange({0x60});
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

ByteVector MifareUltralightRawCommands::fastRead(int start_page, int stop_page)
{
    EXCEPTION_ASSERT_WITH_LOG(start_page >= 0 && start_page <= stop_page &&
                                  stop_page <= 0xff,
                              std::invalid_argument, "Wrong page range.");

    const ByteVector answer =
        exchange({0x3A, static_cast<unsigned char>(start_page),
                        static_cast<unsigned char>(stop_page)});
    checkAnswerSize(answer, static_cast<size_t>(stop_page - start_page + 1) * 4);
    return answer;
}

uint32_t MifareUltralightRawCommands::readCounter(unsigned char counter)
{
    checkCounterNumber(counter);
    const ByteVector answer = exchange({0x39, counter});
    checkAnswerSize(answer, 3);
    return answer[0] | (answer[1] << 8) | (answer[2] << 16);
}

void MifareUltralightRawCommands::incrementCounter(unsigned char counter, uint32_t value)
{
    checkCounterNumber(counter);
    EXCEPTION_ASSERT_WITH_LOG(value <= 0xffffff, std::invalid_argument,
                              "The counters have 24 bits.");

    // The fourth byte of the value is ignored by the card.
    exchangeForAck({0xA5, counter, static_cast<unsigned char>(value & 0xff),
                    static_cast<unsigned char>((value >> 8) & 0xff),
                    static_cast<unsigned char>((value >> 16) & 0xff), 0x00},
                   "The card refused to increment the counter.");
}
}

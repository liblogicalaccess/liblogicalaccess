/**
 * \file elatecsimpleprotocolreadercardadapter.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Reader/card adapter for the Simple Protocol of the Elatec TWN4.
 */

#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecsimpleprotocolreadercardadapter.hpp>

#include <string>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
int hexValue(unsigned char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

std::string errorMessage(unsigned char error)
{
    switch (error)
    {
    case 1: return "unknown function";
    case 2: return "missing parameter";
    case 3: return "unused parameters";
    case 4: return "invalid function";
    case 5: return "parser error";
    default: return "error " + std::to_string(error);
    }
}
}

ElatecSimpleProtocolReaderCardAdapter::ElatecSimpleProtocolReaderCardAdapter(bool binary,
                                                                             bool useCRC)
    : d_binary(binary)
    , d_useCRC(useCRC)
{
}

uint16_t ElatecSimpleProtocolReaderCardAdapter::calculateCRC(const ByteVector &data)
{
    unsigned int crc = 0xFFFF;
    for (auto byte : data)
    {
        byte = static_cast<unsigned char>(byte ^ (crc & 0xFF));
        byte = static_cast<unsigned char>(byte ^ (byte << 4));
        crc  = (((static_cast<unsigned int>(byte) << 8) | (crc >> 8)) ^ (byte >> 4) ^
               (static_cast<unsigned int>(byte) << 3)) &
              0xFFFF;
    }
    return static_cast<uint16_t>(crc);
}

ByteVector ElatecSimpleProtocolReaderCardAdapter::adaptCommand(const ByteVector &command)
{
    EXCEPTION_ASSERT_WITH_LOG(command.size() >= 2, std::invalid_argument,
                              "A command has at least two bytes.");

    ByteVector message = command;
    if (d_useCRC)
    {
        const uint16_t crc = calculateCRC(command);
        message.push_back(static_cast<unsigned char>(crc & 0xFF));
        message.push_back(static_cast<unsigned char>(crc >> 8));
    }

    ByteVector frame;
    if (d_binary)
    {
        frame.push_back(static_cast<unsigned char>(message.size() & 0xFF));
        frame.push_back(static_cast<unsigned char>(message.size() >> 8));
        frame.insert(frame.end(), message.begin(), message.end());
    }
    else
    {
        static const char digits[] = "0123456789ABCDEF";
        for (const auto byte : message)
        {
            frame.push_back(static_cast<unsigned char>(digits[byte >> 4]));
            frame.push_back(static_cast<unsigned char>(digits[byte & 0x0F]));
        }
        frame.push_back('\r');
    }
    return frame;
}

ByteVector ElatecSimpleProtocolReaderCardAdapter::adaptAnswer(const ByteVector &answer)
{
    EXCEPTION_ASSERT_WITH_LOG(
        !answer.empty(), LibLogicalAccessException,
        "No answer from the Elatec reader. It must be a TWN4 with the Simple Protocol "
        "firmware (PRS). For another firmware or for a TWN3, set the protocol in the "
        "reader unit configuration.");

    ByteVector message;
    if (d_binary)
    {
        message = answer;
    }
    else
    {
        EXCEPTION_ASSERT_WITH_LOG(answer.size() % 2 == 0, LibLogicalAccessException,
                                  "The answer of the TWN4 is truncated.");
        for (size_t i = 0; i < answer.size(); i += 2)
        {
            const int high = hexValue(answer[i]);
            const int low  = hexValue(answer[i + 1]);
            EXCEPTION_ASSERT_WITH_LOG(high >= 0 && low >= 0, LibLogicalAccessException,
                                      "The answer of the TWN4 is not in hexadecimal.");
            message.push_back(static_cast<unsigned char>((high << 4) | low));
        }
    }

    if (d_useCRC)
    {
        EXCEPTION_ASSERT_WITH_LOG(message.size() >= 3, LibLogicalAccessException,
                                  "The answer of the TWN4 doesn't have a CRC.");
        const unsigned int crc =
            message[message.size() - 2] |
            (static_cast<unsigned int>(message[message.size() - 1]) << 8);
        message.resize(message.size() - 2);
        EXCEPTION_ASSERT_WITH_LOG(crc == calculateCRC(message), LibLogicalAccessException,
                                  "The CRC of the answer of the TWN4 is wrong.");
    }

    EXCEPTION_ASSERT_WITH_LOG(message[0] == 0, LibLogicalAccessException,
                              "The TWN4 rejected the command: " +
                                  errorMessage(message[0]) + ".");
    return ByteVector(message.begin() + 1, message.end());
}

ByteVector ElatecSimpleProtocolReaderCardAdapter::execute(ElatecSimpleCommand command,
                                                          const ByteVector &parameters,
                                                          long timeout)
{
    ByteVector message = {static_cast<unsigned char>(command >> 8),
                          static_cast<unsigned char>(command & 0xFF)};
    message.insert(message.end(), parameters.begin(), parameters.end());
    return sendCommand(message, timeout);
}

bool ElatecSimpleProtocolReaderCardAdapter::tryExecute(ElatecSimpleCommand command,
                                                       const ByteVector &parameters,
                                                       ByteVector &data, long timeout)
{
    const ByteVector answer = execute(command, parameters, timeout);
    EXCEPTION_ASSERT_WITH_LOG(!answer.empty(), LibLogicalAccessException,
                              "The answer of the TWN4 doesn't have a result.");
    data.assign(answer.begin() + 1, answer.end());
    return answer[0] != 0;
}

ByteVector ElatecSimpleProtocolReaderCardAdapter::readArray(const ByteVector &data,
                                                            size_t offset)
{
    EXCEPTION_ASSERT_WITH_LOG(offset < data.size() &&
                                  data.size() - offset - 1 >= data[offset],
                              LibLogicalAccessException,
                              "The answer of the TWN4 is truncated.");
    const auto begin = data.begin() + static_cast<std::ptrdiff_t>(offset) + 1;
    return ByteVector(begin, begin + data[offset]);
}
}

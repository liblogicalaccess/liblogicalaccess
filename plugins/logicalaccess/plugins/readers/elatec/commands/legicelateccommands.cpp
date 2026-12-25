/**
 * \file legicelateccommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic commands for the Elatec TWN4.
 */

#include <logicalaccess/plugins/readers/elatec/commands/legicelateccommands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecsimpleprotocolreadercardadapter.hpp>

namespace logicalaccess
{
LegicElatecCommands::LegicElatecCommands()
    : LegicCommands(CMD_LEGICELATEC)
{
}

ByteVector LegicElatecCommands::transceive(const ByteVector &command,
                                           unsigned int timeout)
{
    const auto reader = std::dynamic_pointer_cast<ElatecSimpleProtocolReaderCardAdapter>(
        getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(reader, LibLogicalAccessException,
                              "These commands need the Simple Protocol of the TWN4.");
    EXCEPTION_ASSERT_WITH_LOG(command.size() <= 0xFF && timeout <= 0xFFFF,
                              std::invalid_argument,
                              "The LEGIC command or its timeout is too long.");

    ByteVector parameters = {static_cast<unsigned char>(command.size())};
    parameters.insert(parameters.end(), command.begin(), command.end());
    parameters.push_back(0xFF); // Maximum length of the answer
    parameters.push_back(static_cast<unsigned char>(timeout & 0xFF));
    parameters.push_back(static_cast<unsigned char>(timeout >> 8));

    ByteVector data;
    // The reader answers after its own timeout.
    if (!reader->tryExecute(ESC_SM4X00_GENERIC, parameters, data,
                            static_cast<long>(timeout) + 1000))
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "The LEGIC chip didn't answer.",
                                 CardException::EXECUTION_ERROR);
    }
    return ElatecSimpleProtocolReaderCardAdapter::readArray(data);
}
}

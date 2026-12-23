/**
 * \file iso15693commands.cpp
 * \brief ISO15693 commands.
 */

#include <logicalaccess/plugins/cards/iso15693/iso15693commands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
ByteVector ISO15693Commands::sendCustomCommand(unsigned char, unsigned char,
                                               const ByteVector &, bool, bool)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "This reader can't send the commands specific to a chip.");
}
}

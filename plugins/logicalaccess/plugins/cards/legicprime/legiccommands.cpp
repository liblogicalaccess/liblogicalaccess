/**
 * \file legiccommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic commands.
 */

#include <logicalaccess/plugins/cards/legicprime/legiccommands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
[[noreturn]] void throwNotSupported()
{
    throw CardException("The LEGIC segments are not supported with this reader.",
                        CardException::FUNCTION_NOT_SUPPORTED);
}
}

LegicCommands::LegicCommands()
    : Commands(CMD_LEGIC)
{
}

LegicCommands::LegicCommands(std::string ct)
    : Commands(ct)
{
}

std::vector<LegicSegmentInfo> LegicCommands::listSegments()
{
    throwNotSupported();
}

void LegicCommands::selectSegment(unsigned int /*index*/)
{
    throwNotSupported();
}

ByteVector LegicCommands::readSegment(size_t /*offset*/, size_t /*length*/)
{
    throwNotSupported();
}
}

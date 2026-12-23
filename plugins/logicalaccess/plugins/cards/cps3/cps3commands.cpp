/**
 * \file cps3commands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 commands.
 */

#include <logicalaccess/plugins/cards/cps3/cps3commands.hpp>
#include <logicalaccess/plugins/cards/cps3/cpsdata.hpp>

namespace logicalaccess
{
std::string CPS3Commands::getSerialNumber()
{
    return parseCPSSerialNumber(readFile(CPS3_DF_MASTER, CPS3_EF_SERIAL_NUMBER));
}
}

/**
* \file topazpcsccommands.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz PC/SC commands.
*/

#include <logicalaccess/plugins/readers/pcsc/commands/topazpcsccommands.hpp>

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>

namespace logicalaccess
{
TopazPCSCCommands::TopazPCSCCommands()
    : TopazCommands(CMD_TOPAZPCSC)
{
}

TopazPCSCCommands::TopazPCSCCommands(std::string ct)
    : TopazCommands(ct)
{
}

TopazPCSCCommands::~TopazPCSCCommands()
{
}

ByteVector TopazPCSCCommands::readPage(int page)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 0xFF, std::invalid_argument,
                              "The page does not exist.");
    return getPCSCReaderCardAdapter()
        ->sendAPDUCommand(0xFF, 0xB0, static_cast<unsigned char>(page >> 5),
                          static_cast<unsigned char>(page * 8), 8)
        .getData();
}

void TopazPCSCCommands::writePage(int page, const ByteVector &buf)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 0xFF, std::invalid_argument,
                              "The page does not exist.");
    checkPageData(buf);
    getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xFF, 0xD6, static_cast<unsigned char>(page >> 5),
        static_cast<unsigned char>(page * 8), static_cast<unsigned char>(buf.size()), buf);
}
}

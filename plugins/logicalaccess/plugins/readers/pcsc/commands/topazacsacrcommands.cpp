/**
* \file topazacsacrcommands.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz ACS ACR PC/SC commands.
*/

#include <logicalaccess/plugins/readers/pcsc/commands/topazacsacrcommands.hpp>

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>

namespace logicalaccess
{
TopazACSACRCommands::TopazACSACRCommands()
    : TopazCommands(CMD_TOPAZACSACR)
{
}

TopazACSACRCommands::TopazACSACRCommands(std::string ct)
    : TopazCommands(ct)
{
}

TopazACSACRCommands::~TopazACSACRCommands()
{
}

ByteVector TopazACSACRCommands::exchange(const ByteVector &command)
{
    // Pseudo APDU, Data Exchange command of the NFC chip: D5 41 00, then the answer
    ByteVector data = {0xD4, 0x40, 0x01};
    data.insert(data.end(), command.begin(), command.end());
    const ByteVector result =
        getPCSCReaderCardAdapter()
            ->sendAPDUCommand(0xFF, 0x00, 0x00, 0x00, static_cast<unsigned char>(data.size()),
                              data)
            .getData();
    EXCEPTION_ASSERT_WITH_LOG(result.size() > 3 && result[2] == 0x00, CardException,
                              "The card didn't answer.");
    return ByteVector(result.begin() + 3, result.end());
}

unsigned char TopazACSACRCommands::address(int page)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 14, std::invalid_argument,
                              "This reader can only access the pages 0 to 14.");
    return static_cast<unsigned char>(page * 8);
}

ByteVector TopazACSACRCommands::readPage(int page)
{
    const unsigned char start = address(page);
    ByteVector data;
    for (unsigned char i = 0; i < 8; ++i)
    {
        data.push_back(exchange({0x01, static_cast<unsigned char>(start + i)}).back());
    }
    return data;
}

void TopazACSACRCommands::writePage(int page, const ByteVector &buf)
{
    checkPageData(buf);
    const unsigned char start = address(page);
    for (unsigned char i = 0; i < buf.size(); ++i)
    {
        checkWrittenByte(exchange({0x53, static_cast<unsigned char>(start + i), buf[i]}),
                         buf[i]);
    }
}

ByteVector TopazACSACRCommands::readHeader()
{
    const ByteVector all = exchange({0x00});
    return all.size() > 2 ? ByteVector(all.begin(), all.begin() + 2) : ByteVector();
}

bool TopazACSACRCommands::supportsDynamicMemory() const
{
    return false;
}

void TopazACSACRCommands::writeByteNoErase(unsigned char address, unsigned char value)
{
    checkWrittenByte(exchange({0x1A, address, value}), value);
}
}

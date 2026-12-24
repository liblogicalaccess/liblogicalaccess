/**
* \file topazscmcommands.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief Topaz SCM PC/SC commands.
*/

#include <logicalaccess/plugins/readers/pcsc/commands/topazscmcommands.hpp>

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <iostream>
#include <algorithm>
#include <iomanip>
#include <sstream>

#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>

namespace logicalaccess
{
TopazSCMCommands::TopazSCMCommands()
    : TopazCommands(CMD_TOPAZSCM)
{
}

TopazSCMCommands::TopazSCMCommands(std::string ct)
    : TopazCommands(ct)
{
}

TopazSCMCommands::~TopazSCMCommands()
{
}

ByteVector TopazSCMCommands::exchange(unsigned char command, unsigned char address,
                                      const ByteVector &data)
{
    const auto adapter = getPCSCReaderCardAdapter();
    return (data.empty() ? adapter->sendAPDUCommand(0xFF, command, 0x00, address, 0x00)
                         : adapter->sendAPDUCommand(0xFF, command, 0x00, address,
                                                    static_cast<unsigned char>(data.size()),
                                                    data))
        .getData();
}

ByteVector TopazSCMCommands::readPage(int page)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 0xFF, std::invalid_argument,
                              "The page does not exist.");
    if (page > 14)
        return exchange(0x5C, static_cast<unsigned char>(page)); // READ8

    ByteVector data;
    for (unsigned char i = 0; i < 8; ++i)
    {
        const ByteVector result = exchange(0x54, static_cast<unsigned char>(page << 3 | i));
        EXCEPTION_ASSERT_WITH_LOG(!result.empty(), CardException, "The card didn't answer.");
        data.push_back(result[0]);
    }
    return data;
}

void TopazSCMCommands::writePage(int page, const ByteVector &buf)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 0xFF, std::invalid_argument,
                              "The page does not exist.");
    checkPageData(buf);
    if (page > 14)
    {
        ByteVector data = buf;
        data.resize(8, 0x00);
        const ByteVector result = exchange(0x5E, static_cast<unsigned char>(page), data);
        EXCEPTION_ASSERT_WITH_LOG(result.empty() || result == data, CardException,
                                  "The card didn't write the data.");
        return;
    }

    for (unsigned char i = 0; i < buf.size(); ++i)
    {
        checkWrittenByte(
            exchange(0x56, static_cast<unsigned char>(page << 3 | i), {buf[i]}), buf[i]);
    }
}

ByteVector TopazSCMCommands::readHeader()
{
    ByteVector id = exchange(0x50, 0x00); // RID: HR0, HR1, then a part of the identifier
    id.resize((std::min)(id.size(), static_cast<size_t>(2)));
    return id;
}

void TopazSCMCommands::writeByteNoErase(unsigned char address, unsigned char value)
{
    checkWrittenByte(exchange(0x58, address, {value}), value);
}
}

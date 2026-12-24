/**
* \file topazspringcardcommands.cpp
* \brief Topaz commands for SpringCard readers.
*/

#include <logicalaccess/plugins/readers/pcsc/commands/topazspringcardcommands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
TopazSpringCardCommands::TopazSpringCardCommands()
    : TopazPCSCCommands(CMD_TOPAZSPRINGCARD)
{
}

ByteVector TopazSpringCardCommands::readPage(int page)
{
    // H663 manual, 4.3.4: reading 8 bytes only works on the cards with more than 15 pages.
    if (page < 0 || page > 14)
        return TopazPCSCCommands::readPage(page);

    const ByteVector all =
        getPCSCReaderCardAdapter()->sendAPDUCommand(0xFF, 0xB0, 0x00, 0x00, 0x00).getData();
    EXCEPTION_ASSERT_WITH_LOG(all.size() == 120, CardException,
                              "The card returned an unexpected amount of data.");
    return ByteVector(all.begin() + page * 8, all.begin() + (page + 1) * 8);
}

void TopazSpringCardCommands::writePage(int page, const ByteVector &buf)
{
    checkPageData(buf);
    if (page < 0 || page > 14)
    {
        ByteVector data = buf;
        data.resize(8, 0x00);
        TopazPCSCCommands::writePage(page, data);
        return;
    }
    for (size_t i = 0; i < buf.size(); ++i)
    {
        getPCSCReaderCardAdapter()->sendAPDUCommand(
            0xFF, 0xD6, 0x00, static_cast<unsigned char>(page * 8 + i), 0x01, {buf[i]});
    }
}

ByteVector TopazSpringCardCommands::readHeader()
{
    // Complete identifier: HR0 and HR1 are first.
    ByteVector id = getPCSCReaderCardAdapter()
                        ->sendAPDUCommand(0xFF, 0xCA, 0xF0, 0x00, 0x00)
                        .getData();
    // HR0 is always 1xh.
    if (id.size() < 2 || (id[0] & 0xF0) != 0x10)
        return {};
    id.resize(2);
    return id;
}

void TopazSpringCardCommands::writeByteNoErase(unsigned char address, unsigned char value)
{
    getPCSCReaderCardAdapter()->sendAPDUCommand(0xFF, 0xD6, 0x80, address, 0x01, {value});
}
}

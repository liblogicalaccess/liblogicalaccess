/**
 * \file mifareultralightcommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight commands.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>

namespace logicalaccess
{
std::shared_ptr<MifareUltralightChip> MifareUltralightCommands::getMifareUltralightChip()
{
    return std::dynamic_pointer_cast<MifareUltralightChip>(getChip());
}

ByteVector MifareUltralightCommands::readPages(int start_page, int stop_page)
{
    ByteVector ret;

    if (start_page > stop_page)
    {
        THROW_EXCEPTION_WITH_LOG(std::invalid_argument,
                                 "Start page can't be greater than stop page.");
    }

    for (int i = start_page; i <= stop_page; ++i)
    {
        ByteVector data = readPage(i);
        // Some commands implementation returns more than one block (eg. PC/SC)
        if (data.size() > 4)
        {
            i += static_cast<int>((data.size() + 3) / 4) - 1;
        }
        ret.insert(ret.end(), data.begin(), data.end());
    }

    return ret;
}

void MifareUltralightCommands::writePages(int start_page, int stop_page,
                                          const ByteVector &buf)
{
    if (start_page > stop_page)
    {
        THROW_EXCEPTION_WITH_LOG(std::invalid_argument,
                                 "Start page can't be greater than stop page.");
    }

    size_t offset = 0;
    size_t endOfPage = offset + 4;
    size_t size = buf.size();
    ByteVector lastLineData = {};
    for (int i = start_page; i <= stop_page && offset != size; ++i)
    {
        if (offset + 4 > size)
          endOfPage = size;
        else
          endOfPage = offset + 4;
        ByteVector tmp(buf.begin() + offset, buf.begin() + endOfPage);
        if (endOfPage % 4 != 0)
        {
          lastLineData = readPage(i);
          EXCEPTION_ASSERT_WITH_LOG(lastLineData.size() >= 4, LibLogicalAccessException,
                                    "Cannot read the data to keep.");
          tmp.insert(tmp.end(), lastLineData.begin() + (endOfPage - offset), lastLineData.begin() + 4);
        }
        writePage(i, tmp);
        offset = endOfPage;
    }
}

void MifareUltralightCommands::lockPage(int page)
{
    const auto chip = getMifareUltralightChip();
    EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException,
                              "The card must be known to lock a page.");
    int lockBlock             = 0;
    const ByteVector lockBits = chip->getLockBits(page, lockBlock);
    writePage(lockBlock, lockBits);
}
}

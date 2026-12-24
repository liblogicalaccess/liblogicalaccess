/**
 * \file topazcommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Topaz commands.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/topaz/topazcommands.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>

namespace logicalaccess
{
std::shared_ptr<TopazChip> TopazCommands::getTopazChip() const
{
    return std::dynamic_pointer_cast<TopazChip>(getChip());
}

ByteVector TopazCommands::readPages(int start_page, int stop_page)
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
        ret.insert(ret.end(), data.begin(), data.end());
    }

    return ret;
}

void TopazCommands::writePages(int start_page, int stop_page, const ByteVector &buf)
{
    if (start_page > stop_page)
    {
        THROW_EXCEPTION_WITH_LOG(std::invalid_argument,
                                 "Start page can't be greater than stop page.");
    }
    EXCEPTION_ASSERT_WITH_LOG(
        buf.size() == static_cast<size_t>(stop_page - start_page + 1) * 8,
        std::invalid_argument, "There must be 8 bytes per page.");

    size_t offset = 0;
    for (int i = start_page; i <= stop_page; ++i)
    {
        ByteVector tmp(buf.begin() + offset, buf.begin() + offset + 8);
        writePage(i, tmp);
        offset += 8;
    }
}

void TopazCommands::lockPage(int page)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 1 && page <= 12, std::invalid_argument,
                              "Only the pages 1 to 12 can be locked.");

    // Page 14: LOCK0 (pages 0 to 7), LOCK1 (pages 8 to 14), then the OTP bytes
    const size_t index      = page / 8;
    const unsigned char bit = static_cast<unsigned char>(1 << (page % 8));
    const auto isLocked     = [&] {
        const ByteVector locks = readPage(14);
        EXCEPTION_ASSERT_WITH_LOG(locks.size() == 8, CardException,
                                  "Can't read the lock bytes.");
        return (locks[index] & bit) != 0;
    };
    if (isLocked())
        return;
    writeByteNoErase(static_cast<unsigned char>(14 * 8 + index), bit);
    EXCEPTION_ASSERT_WITH_LOG(isLocked(), CardException, "The page wasn't locked.");
}

ByteVector TopazCommands::readHeader()
{
    return {};
}

bool TopazCommands::supportsDynamicMemory() const
{
    return true;
}

void TopazCommands::writeByteNoErase(unsigned char /*address*/, unsigned char /*value*/)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "This reader can't lock the pages of a Topaz.");
}

void TopazCommands::checkPageData(const ByteVector &buf)
{
    EXCEPTION_ASSERT_WITH_LOG(!buf.empty() && buf.size() <= 8, std::invalid_argument,
                              "Bad buffer parameter.");
}

void TopazCommands::checkWrittenByte(const ByteVector &answer, unsigned char value)
{
    // The card returns the byte it holds after the command.
    EXCEPTION_ASSERT_WITH_LOG(answer.empty() || (answer.back() & value) == value,
                              CardException, "The card didn't write the data.");
}
}

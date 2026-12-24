/**
* \file felicacommands.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief FeliCa commands.
*/

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/plugins/cards/felica/felicacommands.hpp>

namespace logicalaccess
{
unsigned short FeliCaCommands::requestService(unsigned short code)
{
    std::vector<unsigned short> codes;
    codes.push_back(code);

    std::vector<unsigned short> versions = requestServices(codes);
    EXCEPTION_ASSERT_WITH_LOG(versions.size() > 0, LibLogicalAccessException,
                              "Wrong versions result.");

    return versions.at(0);
}

ByteVector FeliCaCommands::read(unsigned short code, unsigned short block)
{
    std::vector<unsigned short> blocks;
    blocks.push_back(block);

    return read(code, blocks);
}

ByteVector FeliCaCommands::read(unsigned short code,
                                const std::vector<unsigned short> &blocks)
{
    std::vector<unsigned short> codes;
    codes.push_back(code);

    return read(codes, blocks);
}

void FeliCaCommands::write(unsigned short code, unsigned short block,
                           const ByteVector &data)
{
    std::vector<unsigned short> blocks;
    blocks.push_back(block);

    write(code, blocks, data);
}

void FeliCaCommands::write(unsigned short code, const std::vector<unsigned short> &blocks,
                           const ByteVector &data)
{
    std::vector<unsigned short> codes;
    codes.push_back(code);

    write(codes, blocks, data);
}

ByteVector FeliCaCommands::readAtOnce(unsigned short code,
                                      const std::vector<unsigned short> &blocks)
{
    return read(code, blocks);
}

void FeliCaCommands::writeAtOnce(unsigned short code,
                                 const std::vector<unsigned short> &blocks,
                                 const ByteVector &data)
{
    write(code, blocks, data);
}

ByteVector FeliCaCommands::completeBlocks(const std::vector<unsigned short> &blocks,
                                          ByteVector data)
{
    EXCEPTION_ASSERT_WITH_LOG(!blocks.empty() && (data.size() + 15) / 16 == blocks.size(),
                              std::invalid_argument,
                              "The data must fill the blocks to write.");
    // Only whole blocks can be written.
    data.resize(16 * blocks.size(), 0x00);
    return data;
}

void FeliCaCommands::checkStatusFlags(unsigned char flag1, unsigned char flag2)
{
    if (flag1 == 0xFF && flag2 == 0x71)
    {
        // Only a warning: the data is written.
        LOG(LogLevel::WARNINGS) << "The FeliCa card was written more than its memory is "
                                   "guaranteed for.";
        return;
    }
    EXCEPTION_ASSERT_WITH_LOG(flag1 == 0x00, CardException,
                              "The card refused the command. Status flags: " +
                                  BufferHelper::getHex(ByteVector{flag1, flag2}));
}
}

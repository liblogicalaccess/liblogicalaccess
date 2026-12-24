/**
* \file felicaspringcardcommands.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief FeliCa SpringCard commands.
*/

#include <logicalaccess/plugins/readers/pcsc/commands/felicaspringcardcommands.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>

namespace logicalaccess
{
FeliCaSpringCardCommands::FeliCaSpringCardCommands()
    : FeliCaNativePCSCCommands(CMD_FELICASPRINGCARD)
{
}

FeliCaSpringCardCommands::FeliCaSpringCardCommands(std::string ct)
    : FeliCaNativePCSCCommands(ct)
{
}

FeliCaSpringCardCommands::~FeliCaSpringCardCommands()
{
}

namespace
{
ByteVector serviceCode(unsigned short code)
{
    return {static_cast<unsigned char>(code >> 8),
            static_cast<unsigned char>(code & 0xff)};
}
}

ByteVector FeliCaSpringCardCommands::sendFrame(const ByteVector &frame)
{
    // ENCAPSULATE. Protocol 07h is FeliCa on every SpringCard reader: at 424 kbit/s on
    // the H663 family, at 212 kbit/s on the SpringCore one. The card can use both.
    // The timeout is 125 ms.
    return getPCSCReaderCardAdapter()
        ->sendAPDUCommand(0xFF, 0xFE, 0x07, 0x08,
                          static_cast<unsigned char>(frame.size()), frame)
        .getData();
}

ByteVector FeliCaSpringCardCommands::read(const std::vector<unsigned short> &codes,
                                          const std::vector<unsigned short> &blocks)
{
    ByteVector data;
    for (const unsigned short code : codes)
    {
        // Set the service code READ BINARY uses
        getPCSCReaderCardAdapter()->sendAPDUCommand(0xFF, 0xFB, 0xFC, 0x01, 0x02,
                                                    serviceCode(code));
        for (const unsigned short block : blocks)
        {
            const ByteVector result =
                getPCSCReaderCardAdapter()
                    ->sendAPDUCommand(0xFF, 0xB0, static_cast<unsigned char>(block >> 8),
                                      static_cast<unsigned char>(block & 0xff), 16)
                    .getData();
            data.insert(data.end(), result.begin(), result.end());
        }
    }
    return data;
}

ByteVector FeliCaSpringCardCommands::readAtOnce(unsigned short code,
                                                const std::vector<unsigned short> &blocks)
{
    // READ BINARY only reads one block per command.
    return FeliCaNativePCSCCommands::read(std::vector<unsigned short>{code}, blocks);
}

void FeliCaSpringCardCommands::writeAtOnce(unsigned short code,
                                           const std::vector<unsigned short> &blocks,
                                           const ByteVector &data)
{
    FeliCaNativePCSCCommands::write(std::vector<unsigned short>{code}, blocks, data);
}

void FeliCaSpringCardCommands::write(const std::vector<unsigned short> &codes,
                                     const std::vector<unsigned short> &blocks,
                                     const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(codes.size() == 1, std::invalid_argument,
                              "Exactly one service code is expected.");
    const ByteVector blocksData = completeBlocks(blocks, data);

    // Set the service code UPDATE BINARY uses
    getPCSCReaderCardAdapter()->sendAPDUCommand(0xFF, 0xFB, 0xFC, 0x02, 0x02,
                                                serviceCode(codes[0]));
    for (size_t i = 0; i < blocks.size(); ++i)
    {
        getPCSCReaderCardAdapter()->sendAPDUCommand(
            0xFF, 0xD6, static_cast<unsigned char>(blocks[i] >> 8),
            static_cast<unsigned char>(blocks[i] & 0xff), 16,
            ByteVector(blocksData.begin() + 16 * i, blocksData.begin() + 16 * (i + 1)));
    }
}
}

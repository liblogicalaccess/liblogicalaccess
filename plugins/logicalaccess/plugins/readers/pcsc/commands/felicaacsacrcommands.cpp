/**
 * \file felicaacsacrcommands.cpp
 * \brief FeliCa commands for ACS ACR readers.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/felicaacsacrcommands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
// FeliCa card command codes. The answer has the next code.
const unsigned char REQUEST_SERVICE          = 0x02;
const unsigned char REQUEST_RESPONSE         = 0x04;
const unsigned char READ_WITHOUT_ENCRYPTION  = 0x06;
const unsigned char WRITE_WITHOUT_ENCRYPTION = 0x08;
const unsigned char REQUEST_SYSTEM_CODE      = 0x0C;

const size_t IDM_SIZE = 8;

void addLittleEndian(ByteVector &data, unsigned short value)
{
    data.push_back(static_cast<unsigned char>(value & 0xff));
    data.push_back(static_cast<unsigned char>(value >> 8));
}

/// The service and block lists of the read and write commands.
ByteVector serviceAndBlocks(const std::vector<unsigned short> &codes,
                            const std::vector<unsigned short> &blocks)
{
    EXCEPTION_ASSERT_WITH_LOG(codes.size() == 1, std::invalid_argument,
                              "Exactly one service code is expected.");
    EXCEPTION_ASSERT_WITH_LOG(!blocks.empty() && blocks.size() <= 15,
                              std::invalid_argument,
                              "Between 1 and 15 blocks are expected.");
    ByteVector lists = {0x01};
    addLittleEndian(lists, codes[0]);
    lists.push_back(static_cast<unsigned char>(blocks.size()));
    for (const unsigned short block : blocks)
    {
        if (block <= 0xff)
        {
            lists.push_back(0x80); // The block number is on one byte.
            lists.push_back(static_cast<unsigned char>(block));
        }
        else
        {
            lists.push_back(0x00);
            addLittleEndian(lists, block);
        }
    }
    return lists;
}
}

FeliCaACSACRCommands::FeliCaACSACRCommands()
    : FeliCaCommands(CMD_FELICAACSACR)
{
}

ByteVector FeliCaACSACRCommands::exchange(unsigned char command,
                                          const ByteVector &parameters, size_t minimumSize)
{
    const auto adapter = getPCSCReaderCardAdapter();
    const ByteVector idm =
        adapter->sendAPDUCommand(0xFF, 0xCA, 0x00, 0x00, 0x00).getData();
    EXCEPTION_ASSERT_WITH_LOG(idm.size() == IDM_SIZE, LibLogicalAccessException,
                              "The reader didn't return the IDm of the card.");

    // ACR122U API, "How to Access FeliCa Tags": Data Exchange, then the length of the
    // card command, itself included.
    ByteVector data = {0xD4, 0x40, 0x01,
                       static_cast<unsigned char>(2 + IDM_SIZE + parameters.size()),
                       command};
    data.insert(data.end(), idm.begin(), idm.end());
    data.insert(data.end(), parameters.begin(), parameters.end());
    EXCEPTION_ASSERT_WITH_LOG(data.size() <= 0xff, std::invalid_argument,
                              "Too much data for one command.");

    const ByteVector answer =
        adapter
            ->sendAPDUCommand(0xFF, 0x00, 0x00, 0x00,
                              static_cast<unsigned char>(data.size()), data)
            .getData();
    EXCEPTION_ASSERT_WITH_LOG(answer.size() >= 3 && answer[0] == 0xD5 &&
                                  answer[1] == 0x41,
                              LibLogicalAccessException, "Wrong Data Exchange answer.");
    EXCEPTION_ASSERT_WITH_LOG(answer[2] == 0x00, CardException,
                              "The card didn't answer to the command.");
    const size_t header = 3 + 2 + IDM_SIZE;
    EXCEPTION_ASSERT_WITH_LOG(answer.size() >= header + minimumSize &&
                                  answer[3] == answer.size() - 3 &&
                                  answer[4] == command + 1,
                              CardException, "Wrong FeliCa answer.");
    return ByteVector(answer.begin() + header, answer.end());
}

std::vector<unsigned short> FeliCaACSACRCommands::getSystemCodes()
{
    const ByteVector answer = exchange(REQUEST_SYSTEM_CODE, {}, 1);
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == 1u + 2u * answer[0], CardException,
                              "Wrong system codes answer.");
    std::vector<unsigned short> codes;
    // Unlike the other values, system codes are sent high byte first.
    for (size_t i = 1; i < answer.size(); i += 2)
        codes.push_back(static_cast<unsigned short>((answer[i] << 8) | answer[i + 1]));
    return codes;
}

std::vector<unsigned short>
FeliCaACSACRCommands::requestServices(const std::vector<unsigned short> &codes)
{
    ByteVector parameters = {static_cast<unsigned char>(codes.size())};
    for (const unsigned short code : codes)
        addLittleEndian(parameters, code);
    const ByteVector answer = exchange(REQUEST_SERVICE, parameters, 1);
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == 1u + 2u * answer[0], CardException,
                              "Wrong service versions answer.");
    std::vector<unsigned short> versions;
    for (size_t i = 1; i < answer.size(); i += 2)
        versions.push_back(static_cast<unsigned short>(answer[i] | (answer[i + 1] << 8)));
    return versions;
}

unsigned char FeliCaACSACRCommands::requestResponse()
{
    return exchange(REQUEST_RESPONSE, {}, 1)[0];
}

ByteVector FeliCaACSACRCommands::read(const std::vector<unsigned short> &codes,
                                      const std::vector<unsigned short> &blocks)
{
    const ByteVector answer =
        exchange(READ_WITHOUT_ENCRYPTION, serviceAndBlocks(codes, blocks), 2);
    checkStatusFlags(answer[0], answer[1]);
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == 3 + 16 * blocks.size() &&
                                  answer[2] == blocks.size(),
                              CardException, "Wrong read answer.");
    return ByteVector(answer.begin() + 3, answer.end());
}

void FeliCaACSACRCommands::write(const std::vector<unsigned short> &codes,
                                 const std::vector<unsigned short> &blocks,
                                 const ByteVector &data)
{
    ByteVector parameters       = serviceAndBlocks(codes, blocks);
    const ByteVector blocksData = completeBlocks(blocks, data);
    parameters.insert(parameters.end(), blocksData.begin(), blocksData.end());
    const ByteVector answer = exchange(WRITE_WITHOUT_ENCRYPTION, parameters, 2);
    checkStatusFlags(answer[0], answer[1]);
}
}

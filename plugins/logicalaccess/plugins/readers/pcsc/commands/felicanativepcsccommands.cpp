/**
 * \file felicanativepcsccommands.cpp
 * \brief FeliCa native commands for PC/SC readers.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/felicanativepcsccommands.hpp>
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

FeliCaNativePCSCCommands::FeliCaNativePCSCCommands(std::string ct)
    : FeliCaCommands(ct)
{
}

ByteVector FeliCaNativePCSCCommands::exchange(unsigned char command,
                                          const ByteVector &parameters, size_t minimumSize)
{
    const ByteVector idm = getPCSCReaderCardAdapter()
                               ->sendAPDUCommand(0xFF, 0xCA, 0x00, 0x00, 0x00)
                               .getData();
    EXCEPTION_ASSERT_WITH_LOG(idm.size() == IDM_SIZE, LibLogicalAccessException,
                              "The reader didn't return the IDm of the card.");

    const size_t header = 2 + IDM_SIZE;
    EXCEPTION_ASSERT_WITH_LOG(header + parameters.size() <= 0xff, std::invalid_argument,
                              "Too much data for one command.");
    ByteVector frame = {static_cast<unsigned char>(header + parameters.size()), command};
    frame.insert(frame.end(), idm.begin(), idm.end());
    frame.insert(frame.end(), parameters.begin(), parameters.end());

    const ByteVector answer = sendFrame(frame);
    EXCEPTION_ASSERT_WITH_LOG(answer.size() >= header + minimumSize &&
                                  answer[0] == answer.size() && answer[1] == command + 1,
                              CardException, "Wrong FeliCa answer.");
    return ByteVector(answer.begin() + header, answer.end());
}

std::vector<unsigned short> FeliCaNativePCSCCommands::getSystemCodes()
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
FeliCaNativePCSCCommands::requestServices(const std::vector<unsigned short> &codes)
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

unsigned char FeliCaNativePCSCCommands::requestResponse()
{
    return exchange(REQUEST_RESPONSE, {}, 1)[0];
}

ByteVector FeliCaNativePCSCCommands::read(const std::vector<unsigned short> &codes,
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

void FeliCaNativePCSCCommands::write(const std::vector<unsigned short> &codes,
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

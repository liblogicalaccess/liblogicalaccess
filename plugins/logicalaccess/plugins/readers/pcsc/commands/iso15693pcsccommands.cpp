/**
 * \file iso15693pcsccommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ISO 15693 commands for PC/SC readers.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693pcsccommands.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
/**
 * \brief Check that a write or lock command has been done. The status 62 82 (block or
 * field locked) is only a warning for the result checker: for a read, it's the end of the
 * data.
 */
void checkDone(const ISO7816Response &response)
{
    if (response.getSW1() == 0x62 && response.getSW2() == 0x82)
        THROW_EXCEPTION_WITH_LOG(CardException, "The block or field is locked.",
                                 CardException::SECURITY_STATUS);
    if (response.getSW1() != 0x90 || response.getSW2() != 0x00)
        THROW_EXCEPTION_WITH_LOG(CardException, "The card has not been written.");
}

/**
 * \brief Get the data of an answer, after checking its length.
 */
ByteVector getData(const ISO7816Response &response, size_t minLength)
{
    EXCEPTION_ASSERT_WITH_LOG(response.getData().size() >= minLength, CardException,
                              "The answer of the reader is too short.");
    return response.getData();
}
}

ISO15693PCSCCommands::ISO15693PCSCCommands()
    : ISO15693Commands(CMD_ISO15693PCSC)
{
}

ISO15693PCSCCommands::ISO15693PCSCCommands(std::string ct)
    : ISO15693Commands(ct)
{
}

ISO15693PCSCCommands::~ISO15693PCSCCommands()
{
}

void ISO15693PCSCCommands::stayQuiet()
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x00);
    command.push_back(0x01);

    getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x01, 3, command);
}

ByteVector ISO15693PCSCCommands::readBlock(size_t block, size_t le)
{
    EXCEPTION_ASSERT_WITH_LOG(le <= 0xff, std::invalid_argument,
                              "Too many bytes to read in one command.");
    unsigned char p1 = (block & 0xffff) >> 8;
    unsigned char p2 = static_cast<unsigned char>(block & 0xff);

    return getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xff, 0xb0, p1, p2, static_cast<unsigned char>(le)).getData();
}

void ISO15693PCSCCommands::writeBlock(size_t block, const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty() && data.size() <= 0xff, std::invalid_argument,
                              "Wrong number of bytes to write in one command.");
    unsigned char p1 = (block & 0xffff) >> 8;
    unsigned char p2 = static_cast<unsigned char>(block & 0xff);

    checkDone(getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xff, 0xd6, p1, p2, static_cast<unsigned char>(data.size()), data));
}

void ISO15693PCSCCommands::lockBlock(size_t block)
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x00);
    command.push_back(0x00);
    command.push_back((block & 0xffff) >> 8);
    command.push_back(static_cast<unsigned char>(block & 0xff));

    checkDone(getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x02, 5,
                                                          command));
}

void ISO15693PCSCCommands::writeAFI(size_t afi)
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x02);
    command.push_back(0x00);
    command.push_back((unsigned char)afi);

    checkDone(getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x01, 4,
                                                          command));
}

void ISO15693PCSCCommands::lockAFI()
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x02);
    command.push_back(0x00);

    checkDone(getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x02, 3,
                                                          command));
}

void ISO15693PCSCCommands::writeDSFID(size_t dsfid)
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x03);
    command.push_back(0x00);
    command.push_back((unsigned char)dsfid);

    checkDone(getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x01, 4,
                                                          command));
}

void ISO15693PCSCCommands::lockDSFID()
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x03);
    command.push_back(0x00);

    checkDone(getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x02, 3,
                                                          command));
}

ISO15693Commands::SystemInformation ISO15693PCSCCommands::getSystemInformation()
{
    SystemInformation systeminfo;
    ByteVector result;
    memset(&systeminfo, 0x00, sizeof(systeminfo));

    // AFI information
    try
    {
        result = getData(getPCSCReaderCardAdapter()->sendAPDUCommand(
                             0xff, 0x30, 0x02, 0x00, 0x00),
                         1);
        systeminfo.hasAFI = true;
        systeminfo.AFI    = result[0];
    }
    catch (LibLogicalAccessException &)
    {
        systeminfo.hasAFI = false;
    }

    // DSFID information
    try
    {
        result = getData(getPCSCReaderCardAdapter()->sendAPDUCommand(
                             0xff, 0x30, 0x03, 0x00, 0x00),
                         1);
        systeminfo.hasDSFID = true;
        systeminfo.DSFID    = result[0];
    }
    catch (LibLogicalAccessException &)
    {
        systeminfo.hasDSFID = false;
    }

    // PICC memory size information
    try
    {
        result = getData(getPCSCReaderCardAdapter()->sendAPDUCommand(
                             0xff, 0x30, 0x04, 0x00, 0x00),
                         2);
        systeminfo.hasVICCMemorySize = true;
        systeminfo.blockSize         = (result[1] & 0x1f) + 1;
        systeminfo.nbBlocks          = result[0] + 1;
    }
    catch (LibLogicalAccessException &)
    {
        systeminfo.hasVICCMemorySize = false;
    }

    // IC reference information
    try
    {
        result = getData(getPCSCReaderCardAdapter()->sendAPDUCommand(
                             0xff, 0x30, 0x05, 0x00, 0x00),
                         1);
        systeminfo.hasICReference = true;
        systeminfo.ICReference    = result[0];
    }
    catch (LibLogicalAccessException &)
    {
        systeminfo.hasICReference = false;
    }

    return systeminfo;
}

unsigned char ISO15693PCSCCommands::getSecurityStatus(size_t block)
{
    ByteVector command;
    command.push_back(0x01);
    command.push_back(0x00);
    command.push_back(0x00);
    command.push_back((block & 0xffff) >> 8);
    command.push_back(static_cast<unsigned char>(block & 0xff));

    return getData(getPCSCReaderCardAdapter()->sendAPDUCommand(0xff, 0x30, 0x00, 0x03, 5,
                                                               command, 0x01),
                   1)[0];
}
}
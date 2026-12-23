/**
 * \file icode2commands.cpp
 * \brief iCode SLI, SLIX and SLIX2 commands.
 */

#include <logicalaccess/plugins/cards/icode2/icode2commands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const unsigned char MANUFACTURER_NXP  = 0x04;
const size_t COUNTER_BLOCK            = 79;
const unsigned char LAST_USER_BLOCK   = 78;

ByteVector toBytes(uint32_t value)
{
    return {static_cast<unsigned char>(value), static_cast<unsigned char>(value >> 8),
            static_cast<unsigned char>(value >> 16),
            static_cast<unsigned char>(value >> 24)};
}

/**
 * \brief Get the last bytes of an answer: the reader can have kept the flags before them.
 */
ByteVector lastBytes(const ByteVector &data, size_t size)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= size, CardException,
                              "The answer of the card is too short.");
    return ByteVector(data.end() - static_cast<std::ptrdiff_t>(size), data.end());
}
}

ICode2Commands::ICode2Commands(std::shared_ptr<ISO15693Commands> commands)
    : commands_(commands)
{
    EXCEPTION_ASSERT_WITH_LOG(commands_, std::invalid_argument,
                              "ISO 15693 commands not implemented on this reader.");
}

ByteVector ICode2Commands::send(unsigned char command, const ByteVector &parameters,
                                bool option, bool addressed)
{
    return commands_->sendCustomCommand(command, MANUFACTURER_NXP, parameters, option,
                                        addressed);
}

ByteVector ICode2Commands::encryptPassword(uint32_t password, bool addressed)
{
    const ByteVector random = lastBytes(send(0xB2, {}, false, addressed), 2);
    ByteVector ret          = toBytes(password);
    for (size_t i = 0; i < ret.size(); ++i)
        ret[i] ^= random[i % 2];
    return ret;
}

ICode2Commands::NXPSystemInformation ICode2Commands::getNXPSystemInformation()
{
    const ByteVector data = send(0xAB);
    // [flags], then 7 bytes. More features could follow them.
    const size_t i = data.size() % 4 == 0 ? 1 : 0;
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= i + 7, CardException,
                              "The answer of the card is too short.");
    NXPSystemInformation info;
    info.protectionPointer = data[i];
    info.protection        = data[i + 1];
    info.lockBits          = data[i + 2];
    info.features          = static_cast<uint32_t>(data[i + 3]) |
                    static_cast<uint32_t>(data[i + 4]) << 8 |
                    static_cast<uint32_t>(data[i + 5]) << 16 |
                    static_cast<uint32_t>(data[i + 6]) << 24;
    return info;
}

ByteVector ICode2Commands::readSignature()
{
    return lastBytes(send(0xBD), 32);
}

void ICode2Commands::setPassword(PasswordType type, uint32_t password)
{
    ByteVector parameters = encryptPassword(password);
    parameters.insert(parameters.begin(), type);
    send(0xB3, parameters);
}

void ICode2Commands::changePassword(PasswordType type, uint32_t password)
{
    ByteVector parameters = toBytes(password);
    parameters.insert(parameters.begin(), type);
    send(0xB4, parameters);
}

void ICode2Commands::lockPassword(PasswordType type)
{
    send(0xB5, {type});
}

void ICode2Commands::protectPages(unsigned char pointer, unsigned char protection)
{
    EXCEPTION_ASSERT_WITH_LOG(pointer <= LAST_USER_BLOCK, std::invalid_argument,
                              "The protection pointer is too high.");
    EXCEPTION_ASSERT_WITH_LOG((protection & ~0x33) == 0, std::invalid_argument,
                              "Unknown protection.");
    send(0xB6, {pointer, protection});
}

void ICode2Commands::lockPagesProtection(unsigned char pointer)
{
    send(0xB7, {pointer});
}

void ICode2Commands::enable64BitProtection()
{
    send(0xBB);
}

void ICode2Commands::setEAS()
{
    send(0xA2);
}

void ICode2Commands::resetEAS()
{
    send(0xA3);
}

void ICode2Commands::lockEAS()
{
    send(0xA4);
}

ByteVector ICode2Commands::getEASSequence()
{
    return lastBytes(send(0xA5), 32);
}

void ICode2Commands::writeEASID(uint16_t id)
{
    send(0xA7, {static_cast<unsigned char>(id), static_cast<unsigned char>(id >> 8)});
}

void ICode2Commands::protectEAS()
{
    send(0xA6);
}

void ICode2Commands::protectAFI()
{
    send(0xA6, {}, true);
}

uint16_t ICode2Commands::readCounter()
{
    const ByteVector data = commands_->readBlock(COUNTER_BLOCK, 4);
    EXCEPTION_ASSERT_WITH_LOG(data.size() == 4, CardException,
                              "The answer of the card is too short.");
    return static_cast<uint16_t>(data[0] | (data[1] << 8));
}

void ICode2Commands::incrementCounter()
{
    commands_->writeBlock(COUNTER_BLOCK, {0x01, 0x00, 0x00, 0x00});
}

void ICode2Commands::presetCounter(uint16_t value, bool protectIncrement)
{
    EXCEPTION_ASSERT_WITH_LOG(value != 1, std::invalid_argument,
                              "The counter can't be set to 1: it would be incremented.");
    commands_->writeBlock(COUNTER_BLOCK, {static_cast<unsigned char>(value),
                                          static_cast<unsigned char>(value >> 8), 0x00,
                                          static_cast<unsigned char>(protectIncrement)});
}

void ICode2Commands::enablePrivacy(uint32_t password)
{
    send(0xBA, encryptPassword(password));
}

void ICode2Commands::disablePrivacy(uint32_t password)
{
    ByteVector parameters = encryptPassword(password, false);
    parameters.insert(parameters.begin(), PASSWORD_PRIVACY);
    send(0xB3, parameters, false, false);
}

void ICode2Commands::destroy(uint32_t password)
{
    send(0xB9, encryptPassword(password));
}
}

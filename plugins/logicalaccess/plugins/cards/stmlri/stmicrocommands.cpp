/**
 * \file stmicrocommands.cpp
 * \brief Commands of the STMicroelectronics ISO 15693 chips.
 */

#include <logicalaccess/plugins/cards/stmlri/stmicrocommands.hpp>

#include <algorithm>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const unsigned char MANUFACTURER_ST = 0x02;

ByteVector toBytes(uint64_t value, size_t size)
{
    EXCEPTION_ASSERT_WITH_LOG(size == 8 || value >> (8 * size) == 0, std::invalid_argument,
                              "The password is too long.");
    ByteVector ret;
    for (size_t i = 0; i < size; ++i)
        ret.push_back(static_cast<unsigned char>(value >> (8 * i)));
    return ret;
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

STMicroCommands::STMicroCommands(std::shared_ptr<ISO15693Commands> commands)
    : commands_(commands)
{
    EXCEPTION_ASSERT_WITH_LOG(commands_, std::invalid_argument,
                              "ISO 15693 commands not implemented on this reader.");
}

STMicroCommands::Family STMicroCommands::getFamily()
{
    if (family_ != Family::UNKNOWN)
        return family_;

    const auto info = commands_->getSystemInformation();
    if (!info.hasICReference)
        return Family::UNKNOWN;
    switch (info.ICReference)
    {
    case 0x08: family_ = Family::ST25TV02KC; break;
    // The LRI2K only documents the 6 first bits: 001000xx. 23h is the ST25TV02K.
    case 0x20:
    case 0x21:
    case 0x22: family_ = Family::LRI2K; break;
    // AN5614 tells 23h, the data sheet 45h.
    case 0x23:
    case 0x45: family_ = Family::ST25TV02K; break;
    case 0x24:
    case 0x26:
    case 0x50:
    case 0x51: family_ = Family::ST25DV; break;
    case 0x38:
    case 0x39: family_ = Family::ST25DV02K; break;
    case 0x49: family_ = Family::ST25TV16KC; break;
    case 0x4E:
    case 0x5A:
    case 0x5E: family_ = Family::M24LR; break;
    default:;
    }
    return family_;
}

void STMicroCommands::require(std::initializer_list<Family> families)
{
    EXCEPTION_ASSERT_WITH_LOG(
        std::find(families.begin(), families.end(), getFamily()) != families.end(),
        CardException, "This card doesn't support the command, or its model is unknown.");
}

ByteVector STMicroCommands::send(unsigned char command, const ByteVector &parameters,
                                 bool addressed)
{
    return commands_->sendCustomCommand(command, MANUFACTURER_ST, parameters, false,
                                        addressed);
}

ByteVector STMicroCommands::readConfiguration(const ByteVector &address, size_t size)
{
    require({Family::M24LR, Family::ST25TV02K, Family::ST25TV02KC, Family::ST25TV16KC,
             Family::ST25DV, Family::ST25DV02K});
    const size_t expected =
        family_ == Family::M24LR ? 0 : (family_ == Family::ST25TV02KC ? 2 : 1);
    EXCEPTION_ASSERT_WITH_LOG(address.size() == expected, std::invalid_argument,
                              "The size of the address is wrong for this card.");
    return lastBytes(send(0xA0, address), size);
}

void STMicroCommands::writeConfiguration(const ByteVector &address, const ByteVector &value)
{
    require({Family::ST25TV02K, Family::ST25TV02KC, Family::ST25TV16KC, Family::ST25DV,
             Family::ST25DV02K});
    const bool isTV02KC = family_ == Family::ST25TV02KC;
    EXCEPTION_ASSERT_WITH_LOG(address.size() == (isTV02KC ? 2u : 1u), std::invalid_argument,
                              "The size of the address is wrong for this card.");
    EXCEPTION_ASSERT_WITH_LOG(!value.empty() && value.size() <= (isTV02KC ? 4u : 1u),
                              std::invalid_argument,
                              "The size of the value is wrong for this card.");
    ByteVector parameters = address;
    parameters.insert(parameters.end(), value.begin(), value.end());
    send(0xA1, parameters);
}

ByteVector STMicroCommands::encrypt(ByteVector password, bool addressed)
{
    // ST25TV02KC data sheet, 5.1.3
    const ByteVector random = lastBytes(send(0xB4, {}, addressed), 2);
    for (size_t i = 0; i < password.size(); ++i)
        password[i] ^= random[i % 2];
    return password;
}

ByteVector STMicroCommands::passwordBytes(unsigned char number, uint64_t password,
                                          bool singleArea)
{
    require({Family::M24LR, Family::ST25TV02KC, Family::ST25TV16KC, Family::ST25DV,
             Family::ST25DV02K});
    EXCEPTION_ASSERT_WITH_LOG(number <= 3 && (number != 0 || family_ != Family::M24LR),
                              std::invalid_argument, "Unknown password number.");
    const bool canBeSingle =
        number == 1 && (family_ == Family::ST25TV02KC || family_ == Family::ST25DV02K);
    EXCEPTION_ASSERT_WITH_LOG(!singleArea || canBeSingle, std::invalid_argument,
                              "Only the password 1 of some cards depends on the areas.");

    const bool is64Bit =
        singleArea || family_ == Family::ST25TV16KC || family_ == Family::ST25DV;
    const ByteVector bytes = toBytes(password, is64Bit ? 8 : 4);
    return family_ == Family::ST25TV02KC ? encrypt(bytes) : bytes;
}

void STMicroCommands::presentPassword(unsigned char number, uint64_t password,
                                      bool singleArea)
{
    ByteVector parameters = passwordBytes(number, password, singleArea);
    parameters.insert(parameters.begin(), number);
    send(0xB3, parameters);
}

void STMicroCommands::writePassword(unsigned char number, uint64_t password, bool singleArea)
{
    // The data sheet of the ST25DV02K only has 32 bits for this command.
    EXCEPTION_ASSERT_WITH_LOG(!singleArea || getFamily() == Family::ST25TV02KC,
                              std::invalid_argument,
                              "The password of a single area can't be changed on this card.");
    ByteVector parameters = passwordBytes(number, password, singleArea);
    parameters.insert(parameters.begin(), number);
    send(0xB1, parameters);
}

void STMicroCommands::setEAS()
{
    require({Family::ST25TV02K});
    send(0xA2);
}

void STMicroCommands::resetEAS()
{
    require({Family::ST25TV02K});
    send(0xA3);
}

void STMicroCommands::lockEAS()
{
    require({Family::ST25TV02K});
    send(0xA4);
}

void STMicroCommands::writeEASID(uint16_t id)
{
    require({Family::ST25TV02K});
    send(0xA7, toBytes(id, 2));
}

void STMicroCommands::writeKillPassword(uint32_t password)
{
    require({Family::LRI2K, Family::ST25TV02K});
    ByteVector parameters = toBytes(password, 4);
    parameters.insert(parameters.begin(), 0x00);
    send(0xB1, parameters);
}

void STMicroCommands::lockKillPassword()
{
    require({Family::LRI2K, Family::ST25TV02K});
    send(0xB2, {0x00, 0x01});
}

void STMicroCommands::enablePrivacy(uint32_t password)
{
    require({Family::ST25TV02KC});
    ByteVector parameters = encrypt(toBytes(password, 4));
    parameters.insert(parameters.begin(), 0x03);
    send(0xBA, parameters);
}

void STMicroCommands::disablePrivacy(uint32_t password)
{
    // The card doesn't answer to anything else in this mode: it can't be identified.
    ByteVector parameters = encrypt(toBytes(password, 4), false);
    parameters.insert(parameters.begin(), 0x03);
    send(0xBA, parameters, false);
}

void STMicroCommands::kill(uint32_t password)
{
    require({Family::LRI2K, Family::ST25TV02K, Family::ST25TV02KC});
    ByteVector parameters = toBytes(password, 4);
    if (family_ == Family::ST25TV02KC)
        parameters = encrypt(parameters);
    parameters.insert(parameters.begin(), 0x00);
    send(0xA6, parameters);
}
}

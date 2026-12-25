/**
 * \file mifareelateccommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Classic commands for the Elatec TWN4.
 */

#include <logicalaccess/plugins/readers/elatec/commands/mifareelateccommands.hpp>

#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const size_t BLOCK_LENGTH = 16;
const size_t KEY_LENGTH   = 6;

unsigned char getSector(unsigned char blockno)
{
    return static_cast<unsigned char>(blockno < 128 ? blockno / 4
                                                    : 32 + (blockno - 128) / 16);
}

void checkKeyStorage(const std::shared_ptr<KeyStorage> &storage)
{
    EXCEPTION_ASSERT_WITH_LOG(
        std::dynamic_pointer_cast<ComputerMemoryKeyStorage>(storage),
        LibLogicalAccessException,
        "The key storage type is not supported for this card/reader.");
}
}

MifareElatecCommands::MifareElatecCommands()
    : MifareCommands(CMD_MIFAREELATEC)
{
}

std::shared_ptr<ElatecSimpleProtocolReaderCardAdapter>
MifareElatecCommands::getReader() const
{
    const auto reader = std::dynamic_pointer_cast<ElatecSimpleProtocolReaderCardAdapter>(
        getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(reader, LibLogicalAccessException,
                              "These commands need the Simple Protocol of the TWN4.");
    return reader;
}

ByteVector MifareElatecCommands::readBinary(unsigned char blockno, size_t len)
{
    EXCEPTION_ASSERT_WITH_LOG(len <= BLOCK_LENGTH, std::invalid_argument,
                              "A block has 16 bytes.");
    ByteVector data;
    if (!getReader()->tryExecute(ESC_MIFARE_CLASSIC_READ, {blockno}, data))
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "Can't read the Mifare block.",
                                 CardException::SECURITY_STATUS);
    }
    EXCEPTION_ASSERT_WITH_LOG(data.size() == BLOCK_LENGTH, LibLogicalAccessException,
                              "The TWN4 didn't return a whole Mifare block.");
    data.resize(len);
    return data;
}

void MifareElatecCommands::updateBinary(unsigned char blockno, const ByteVector &buf)
{
    EXCEPTION_ASSERT_WITH_LOG(buf.size() == BLOCK_LENGTH, std::invalid_argument,
                              "A block has 16 bytes.");
    ByteVector parameters = {blockno};
    parameters.insert(parameters.end(), buf.begin(), buf.end());

    ByteVector data;
    if (!getReader()->tryExecute(ESC_MIFARE_CLASSIC_WRITE, parameters, data))
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "Can't write the Mifare block.",
                                 CardException::SECURITY_STATUS);
    }
}

bool MifareElatecCommands::loadKey(unsigned char keyno, MifareKeyType /*keytype*/,
                                   std::shared_ptr<MifareKey> key, bool /*vol*/)
{
    EXCEPTION_ASSERT_WITH_LOG(key, std::invalid_argument, "key cannot be null.");
    const ByteVector data = key->getData();
    EXCEPTION_ASSERT_WITH_LOG(data.size() == KEY_LENGTH, std::invalid_argument,
                              "A Mifare key has 6 bytes.");
    d_keys[keyno] = data;
    return true;
}

void MifareElatecCommands::loadKey(std::shared_ptr<Location> location,
                                   MifareKeyType keytype, std::shared_ptr<MifareKey> key)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");
    EXCEPTION_ASSERT_WITH_LOG(key, std::invalid_argument, "key cannot be null.");
    checkKeyStorage(key->getKeyStorage());
    loadKey(0, keytype, key);
}

void MifareElatecCommands::authenticate(unsigned char blockno, unsigned char keyno,
                                        MifareKeyType keytype)
{
    const auto key = d_keys.find(keyno);
    EXCEPTION_ASSERT_WITH_LOG(key != d_keys.end(), LibLogicalAccessException,
                              "The Mifare key must be loaded before.");

    ByteVector parameters = key->second;
    parameters.push_back(keytype == KT_KEY_B ? 0x01 : 0x00);
    parameters.push_back(getSector(blockno));

    ByteVector data;
    if (getReader()->tryExecute(ESC_MIFARE_CLASSIC_LOGIN, parameters, data))
        return;

    // The card doesn't answer after a wrong key, until it is selected again.
    getReader()->tryExecute(ESC_SEARCH_TAG, {0x20}, data);
    THROW_EXCEPTION_WITH_LOG(CardException, "Mifare authentication failed.",
                             CardException::SECURITY_STATUS);
}

void MifareElatecCommands::authenticate(unsigned char blockno,
                                        std::shared_ptr<KeyStorage> key_storage,
                                        MifareKeyType keytype)
{
    checkKeyStorage(key_storage);
    authenticate(blockno, 0, keytype);
}

void MifareElatecCommands::changeValue(ElatecSimpleCommand command, uint8_t blockno,
                                       uint32_t value)
{
    const ByteVector parameters = {blockno, static_cast<unsigned char>(value & 0xFF),
                                   static_cast<unsigned char>((value >> 8) & 0xFF),
                                   static_cast<unsigned char>((value >> 16) & 0xFF),
                                   static_cast<unsigned char>((value >> 24) & 0xFF)};
    ByteVector data;
    if (!getReader()->tryExecute(command, parameters, data))
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "Can't change the Mifare value block.",
                                 CardException::EXECUTION_ERROR);
    }
}

void MifareElatecCommands::increment(uint8_t blockno, uint32_t value)
{
    changeValue(ESC_MIFARE_CLASSIC_INCREMENT, blockno, value);
}

void MifareElatecCommands::decrement(uint8_t blockno, uint32_t value)
{
    changeValue(ESC_MIFARE_CLASSIC_DECREMENT, blockno, value);
}

void MifareElatecCommands::copyValueBlock(uint8_t source, uint8_t target)
{
    checkValueBlocks(source, target);
    ByteVector data;
    if (!getReader()->tryExecute(ESC_MIFARE_CLASSIC_COPY, {source, target}, data))
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "Can't copy the Mifare value block.",
                                 CardException::EXECUTION_ERROR);
    }
}
}

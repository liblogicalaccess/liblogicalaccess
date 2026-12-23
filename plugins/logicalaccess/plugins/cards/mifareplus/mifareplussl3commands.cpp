/**
 * \file mifareplussl3commands.cpp
 * \author Xavier SCHMERBER <xavier.schmerber@gmail.com>
 * \brief MifarePlus SL3 commands.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/cards/readercardadapter.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3commands.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifarepluschip.hpp>

namespace logicalaccess
{
namespace
{
const size_t BLOCK_SIZE = 16;
const size_t MAC_SIZE   = 8;

/// The keys are above the data blocks, and are never sent in plain.
const uint16_t FIRST_KEY_NUMBER = 0x4000;

void checkMac(const ByteVector &expected, ByteVector::const_iterator received)
{
    EXCEPTION_ASSERT_WITH_LOG(std::equal(expected.begin(), expected.end(), received),
                              CardException, "Invalid MAC in the MifarePlus answer.");
}
}

bool MifarePlusSL3Commands_NEW::authenticate(int sector, std::shared_ptr<AES128Key> key,
                                             MifareKeyType type)
{
    auth_.reset(new MifarePlusSL3Auth(getReaderCardAdapter()));
    return auth_->firstAuthenticate(sector, key, type);
}

bool MifarePlusSL3Commands_NEW::followingAuthenticate(int sector,
                                                      std::shared_ptr<AES128Key> key,
                                                      MifareKeyType type)
{
    return session().followingAuthenticate(sector, key, type);
}

MifarePlusSL3Auth &MifarePlusSL3Commands_NEW::session()
{
    EXCEPTION_ASSERT_WITH_LOG(auth_ && auth_->isAuthenticated(), LibLogicalAccessException,
                              "Not authenticated.");
    return *auth_;
}

ByteVector MifarePlusSL3Commands_NEW::readBlocks(uint16_t blockno, uint8_t count,
                                                 bool encrypted)
{
    EXCEPTION_ASSERT_WITH_LOG(count >= 1 && count <= 15, std::invalid_argument,
                              "Between 1 and 15 blocks can be read.");
    MifarePlusSL3Auth &auth = session();

    ByteVector command   = {static_cast<uint8_t>(encrypted ? 0x31 : 0x33),
                          static_cast<uint8_t>(blockno & 0xFF),
                          static_cast<uint8_t>(blockno >> 8), count};
    const ByteVector mac = auth.computeReadMac(command[0], blockno, count);
    command.insert(command.end(), mac.begin(), mac.end());

    try
    {
        const size_t size       = count * BLOCK_SIZE;
        const ByteVector answer = getReaderCardAdapter()->sendCommand(command);
        const ByteVector payload =
            MifarePlusSL3Auth::extractPayload(answer, size + MAC_SIZE);
        const ByteVector data(payload.begin(), payload.begin() + size);

        ++auth.read_counter_;
        checkMac(auth.computeReadAnswerMac(answer[0], blockno, count, data),
                 payload.begin() + size);
        return encrypted ? auth.decipherReadData(data) : data;
    }
    catch (...)
    {
        auth.invalidate();
        throw;
    }
}

void MifarePlusSL3Commands_NEW::writeBlock(uint16_t blockno, const ByteVector &data,
                                           bool encrypted)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == BLOCK_SIZE, std::invalid_argument,
                              "A block has 16 bytes.");
    EXCEPTION_ASSERT_WITH_LOG(encrypted || blockno < FIRST_KEY_NUMBER,
                              std::invalid_argument, "Keys must be written encrypted.");
    MifarePlusSL3Auth &auth = session();

    ByteVector command       = {static_cast<uint8_t>(encrypted ? 0xA1 : 0xA3),
                          static_cast<uint8_t>(blockno & 0xFF),
                          static_cast<uint8_t>(blockno >> 8)};
    const ByteVector payload = encrypted ? auth.cipherWriteData(data) : data;
    const ByteVector mac     = auth.computeWriteMac(command[0], blockno, payload);
    command.insert(command.end(), payload.begin(), payload.end());
    command.insert(command.end(), mac.begin(), mac.end());

    try
    {
        const ByteVector answer = getReaderCardAdapter()->sendCommand(command);
        const ByteVector answerMac = MifarePlusSL3Auth::extractPayload(answer, MAC_SIZE);

        ++auth.write_counter_;
        checkMac(auth.computeWriteAnswerMac(answer[0]), answerMac.begin());
    }
    catch (...)
    {
        auth.invalidate();
        throw;
    }
}

void MifarePlusSL3Commands_NEW::changeKey(int sector, MifareKeyType type,
                                          std::shared_ptr<AES128Key> newKey)
{
    EXCEPTION_ASSERT_WITH_LOG(newKey && newKey->getData().size() == AES128_KEY_SIZE,
                              std::invalid_argument, "An AES key is required.");
    writeBlock(MifarePlusChip::key_number_from_sector(sector, type), newKey->getData());
}

ByteVector MifarePlusSL3Commands_NEW::readBinaryPlain(unsigned char blockno, size_t len)
{
    const size_t count = (len + BLOCK_SIZE - 1) / BLOCK_SIZE;
    EXCEPTION_ASSERT_WITH_LOG(count >= 1 && count <= 15, std::invalid_argument,
                              "Between 1 and 15 blocks can be read.");
    return readBlocks(blockno, static_cast<uint8_t>(count), false);
}

void MifarePlusSL3Commands_NEW::resetAuth()
{
    auth_.reset();
    getReaderCardAdapter()->sendCommand({0x78});
}
}

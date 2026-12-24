/**
 * \file felicalitecommands.cpp
 * \brief Security features of the FeliCa Lite and FeliCa Lite-S.
 */

#include <logicalaccess/plugins/cards/felica/felicalitecommands.hpp>

#include <algorithm>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
// FeliCa Lite-S User's Manual, 3.1
const unsigned short BLOCK_RC    = 0x80; // Random challenge
const unsigned short BLOCK_MAC   = 0x81;
const unsigned short BLOCK_ID    = 0x82;
const unsigned short BLOCK_D_ID  = 0x83; // IDm and PMm
const unsigned short BLOCK_CKV   = 0x86; // Card key version
const unsigned short BLOCK_CK    = 0x87; // Card key
const unsigned short BLOCK_MC    = 0x88; // Memory configuration
const unsigned short BLOCK_WCNT  = 0x90; // Write counter
const unsigned short BLOCK_MAC_A = 0x91;
const unsigned short BLOCK_STATE = 0x92;

const size_t BLOCK_SIZE = 16;
const size_t MAC_SIZE   = 8;

/// The card has the least significant byte first, and DES the most significant one.
ByteVector reverseEach8(ByteVector data)
{
    for (size_t i = 0; i + 8 <= data.size(); i += 8)
        std::reverse(data.begin() + i, data.begin() + i + 8);
    return data;
}

uint16_t getWord(const ByteVector &data, size_t index)
{
    return static_cast<uint16_t>(data[index] | (data[index + 1] << 8));
}

void setWord(ByteVector &data, size_t index, uint16_t value)
{
    data[index]     = static_cast<unsigned char>(value & 0xFF);
    data[index + 1] = static_cast<unsigned char>(value >> 8);
}
}

FeliCaLiteCommands::FeliCaLiteCommands(std::shared_ptr<FeliCaCommands> commands, bool isLiteS)
    : commands_(commands)
    , isLiteS_(isLiteS)
{
    EXCEPTION_ASSERT_WITH_LOG(commands_, std::invalid_argument,
                              "FeliCa commands not implemented on this reader.");
}

std::string FeliCaLiteCommands::readCardType(FeliCaCommands &commands, const ByteVector &idm)
{
    ByteVector id;
    try
    {
        id = commands.read(FELICA_CODE_NDEF_READ, BLOCK_D_ID);
    }
    catch (const std::exception &)
    {
        return ""; // The other cards don't have this block.
    }
    if (id.size() != BLOCK_SIZE || idm.size() != 8 ||
        !std::equal(idm.begin(), idm.end(), id.begin()))
        return "";

    // IC type, second byte of the PMm
    switch (id[9])
    {
    case 0xF0: return CHIP_FELICALITE;
    case 0xF1:                         // FeliCa Lite-S
    case 0xF2: return CHIP_FELICALITES; // FeliCa Link in Lite-S mode
    default: return "";
    }
}

ByteVector FeliCaLiteCommands::computeSessionKey(const ByteVector &cardKey,
                                                 const ByteVector &challenge)
{
    EXCEPTION_ASSERT_WITH_LOG(cardKey.size() == 16 && challenge.size() == 16,
                              std::invalid_argument,
                              "The key and the challenge must have 16 bytes.");
    return reverseEach8(
        DESHelper::DESEncrypt(reverseEach8(challenge), reverseEach8(cardKey), {}));
}

ByteVector FeliCaLiteCommands::computeMac(const ByteVector &sessionKey,
                                          const ByteVector &challenge, const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(sessionKey.size() == 16 && challenge.size() == 16 &&
                                  !data.empty() && data.size() % 8 == 0,
                              std::invalid_argument, "Wrong size of data for a MAC.");
    const ByteVector iv(challenge.begin(), challenge.begin() + 8);
    const ByteVector result = reverseEach8(DESHelper::DESEncrypt(
        reverseEach8(data), reverseEach8(sessionKey), reverseEach8(iv)));
    return ByteVector(result.end() - MAC_SIZE, result.end());
}

void FeliCaLiteCommands::requireSession() const
{
    EXCEPTION_ASSERT_WITH_LOG(!sessionKey_.empty(), LibLogicalAccessException,
                              "The card must be authenticated first.");
}

void FeliCaLiteCommands::requireLiteS() const
{
    EXCEPTION_ASSERT_WITH_LOG(isLiteS_, LibLogicalAccessException,
                              "Only the FeliCa Lite-S has this feature.");
}

ByteVector FeliCaLiteCommands::readBlock(unsigned short block)
{
    const ByteVector data = commands_->read(FELICA_CODE_NDEF_READ, block);
    EXCEPTION_ASSERT_WITH_LOG(data.size() == BLOCK_SIZE, CardException,
                              "The card returned an incomplete block.");
    return data;
}

void FeliCaLiteCommands::authenticateCard(const std::shared_ptr<TripleDESKey> &key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && !key->isEmpty(), std::invalid_argument,
                              "The key cannot be empty.");
    sessionKey_.clear();
    const ByteVector challenge  = RandomHelper::bytes(BLOCK_SIZE);
    const ByteVector sessionKey = computeSessionKey(key->getData(), challenge);
    commands_->write(FELICA_CODE_NDEF_WRITE, BLOCK_RC, challenge);

    challenge_  = challenge;
    sessionKey_ = sessionKey;
    readWithMac({BLOCK_ID}); // Closes the session if the MAC is wrong
}

void FeliCaLiteCommands::authenticateReader()
{
    requireLiteS();
    ByteVector state(BLOCK_SIZE, 0x00);
    state[0] = 0x01;
    writeWithMac(BLOCK_STATE, state);
    EXCEPTION_ASSERT_WITH_LOG(readWithMac({BLOCK_STATE})[0] == 0x01, CardException,
                              "The card refused the authentication of the reader.");
}

ByteVector FeliCaLiteCommands::readWithMac(const std::vector<unsigned short> &blocks)
{
    requireSession();
    EXCEPTION_ASSERT_WITH_LOG(!blocks.empty() && blocks.size() <= 3, std::invalid_argument,
                              "Between 1 and 3 blocks can be read with a MAC.");

    std::vector<unsigned short> allBlocks = blocks;
    allBlocks.push_back(isLiteS_ ? BLOCK_MAC_A : BLOCK_MAC);
    const ByteVector answer = commands_->readAtOnce(FELICA_CODE_NDEF_READ, allBlocks);
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == allBlocks.size() * BLOCK_SIZE, CardException,
                              "The card returned an unexpected amount of data.");

    const auto macBegin = answer.end() - BLOCK_SIZE;
    const ByteVector data(answer.begin(), macBegin);
    ByteVector signedData;
    if (isLiteS_)
    {
        // The MAC also covers the numbers of the blocks, on 2 bytes, FFFFh for the missing
        // ones.
        signedData.assign(8, 0xFF);
        for (size_t i = 0; i < allBlocks.size(); ++i)
            setWord(signedData, 2 * i, allBlocks[i]);
    }
    signedData.insert(signedData.end(), data.begin(), data.end());

    if (computeMac(sessionKey_, challenge_, signedData) !=
        ByteVector(macBegin, macBegin + MAC_SIZE))
    {
        sessionKey_.clear();
        THROW_EXCEPTION_WITH_LOG(CardException,
                                 "Wrong MAC: the key is wrong, or the data was changed.");
    }
    return data;
}

void FeliCaLiteCommands::writeWithMac(unsigned short block, const ByteVector &data)
{
    requireLiteS();
    requireSession();
    EXCEPTION_ASSERT_WITH_LOG(data.size() == BLOCK_SIZE && block <= 0xFF,
                              std::invalid_argument, "A block of 16 bytes is expected.");

    // The counter has 3 bytes, then a zero. A FeliCa Link uses the 4 bytes.
    const ByteVector counterBlock = readWithMac({BLOCK_WCNT});
    const ByteVector counter(counterBlock.begin(), counterBlock.begin() + 4);

    ByteVector signedData = counter;
    signedData.resize(8);
    setWord(signedData, 4, block);
    setWord(signedData, 6, BLOCK_MAC_A);
    signedData.insert(signedData.end(), data.begin(), data.end());

    ByteVector writeKey = sessionKey_;
    std::rotate(writeKey.begin(), writeKey.begin() + 8, writeKey.end());

    ByteVector blocks    = data;
    const ByteVector mac = computeMac(writeKey, challenge_, signedData);
    blocks.insert(blocks.end(), mac.begin(), mac.end());
    blocks.insert(blocks.end(), counter.begin(), counter.end());
    blocks.resize(2 * BLOCK_SIZE, 0x00);
    commands_->writeAtOnce(FELICA_CODE_NDEF_WRITE, {block, BLOCK_MAC_A}, blocks);
}

uint16_t FeliCaLiteCommands::getKeyVersion()
{
    return getWord(readBlock(BLOCK_CKV), 0);
}

void FeliCaLiteCommands::changeKey(const std::shared_ptr<TripleDESKey> &key)
{
    changeKey(key, nullptr);
}

void FeliCaLiteCommands::changeKey(const std::shared_ptr<TripleDESKey> &key,
                                   uint16_t version)
{
    changeKey(key, &version);
}

void FeliCaLiteCommands::changeKey(const std::shared_ptr<TripleDESKey> &key,
                                   const uint16_t *version)
{
    EXCEPTION_ASSERT_WITH_LOG(key && !key->isEmpty() && key->getData().size() == BLOCK_SIZE,
                              std::invalid_argument, "The key must have 16 bytes.");
    const Configuration configuration = readConfiguration();
    const bool withMac                = !configuration.systemWritable;
    if (withMac)
    {
        EXCEPTION_ASSERT_WITH_LOG(isLiteS_ && configuration.keyChangeWithMac, CardException,
                                  "The key of this card can't be changed anymore.");
        requireSession();
    }

    const auto write = [&](unsigned short block, const ByteVector &data) {
        if (withMac)
            writeWithMac(block, data);
        else
            commands_->write(FELICA_CODE_NDEF_WRITE, block, data);
    };
    if (version)
    {
        ByteVector data(BLOCK_SIZE, 0x00);
        setWord(data, 0, *version);
        write(BLOCK_CKV, data);
    }
    write(BLOCK_CK, key->getData());
    authenticateCard(key); // The key can't be read: this is how to check it.
}

FeliCaLiteCommands::Configuration FeliCaLiteCommands::readConfiguration()
{
    const ByteVector data       = readBlock(BLOCK_MC);
    const uint16_t blocks       = getWord(data, 0);
    Configuration configuration = {};
    configuration.writableBlocks        = blocks & 0x7FFF;
    configuration.configurationWritable = (blocks & 0x8000) != 0;
    configuration.systemWritable        = data[2] == 0xFF;
    configuration.ndef                  = data[3] == 0x01;
    if (isLiteS_)
    {
        configuration.keyChangeWithMac      = (data[5] & 0x01) != 0;
        configuration.readAuthentication    = getWord(data, 6) & 0x7FFF;
        configuration.writeAuthentication   = getWord(data, 8) & 0x7FFF;
        configuration.writeMac              = getWord(data, 10) & 0x7FFF;
        configuration.authenticationWithMac = (data[12] & 0x01) != 0;
    }
    return configuration;
}

void FeliCaLiteCommands::writeConfiguration(const Configuration &configuration)
{
    const uint16_t masks = configuration.writableBlocks | configuration.readAuthentication |
                           configuration.writeAuthentication | configuration.writeMac;
    EXCEPTION_ASSERT_WITH_LOG((masks & 0x8000) == 0, std::invalid_argument,
                              "Only the blocks 0 to 14 have access rights.");
    const bool needsReader =
        configuration.readAuthentication != 0 || configuration.writeAuthentication != 0;
    EXCEPTION_ASSERT_WITH_LOG(
        isLiteS_ || (!needsReader && configuration.writeMac == 0 &&
                     !configuration.keyChangeWithMac && !configuration.authenticationWithMac),
        std::invalid_argument, "A FeliCa Lite can't authenticate the reader.");
    EXCEPTION_ASSERT_WITH_LOG(!needsReader || configuration.authenticationWithMac,
                              std::invalid_argument,
                              "Without authenticationWithMac, no key is needed to pass the "
                              "authentication.");

    const ByteVector current  = readBlock(BLOCK_MC);
    ByteVector data           = current;
    const bool systemWritable = data[2] == 0xFF;
    EXCEPTION_ASSERT_WITH_LOG(systemWritable || (data[1] & 0x80) != 0, CardException,
                              "The configuration of this card can't be changed anymore.");
    setWord(data, 0,
            static_cast<uint16_t>(configuration.writableBlocks |
                                  (configuration.configurationWritable ? 0x8000 : 0)));
    data[2] = configuration.systemWritable ? 0xFF : 0x00;
    data[3] = configuration.ndef ? 0x01 : 0x00;
    if (systemWritable)
        data[4] = 0x07; // RF parameter: the only value the manual allows
    if (isLiteS_)
    {
        data[5] = configuration.keyChangeWithMac ? 0x01 : 0x00;
        setWord(data, 6, configuration.readAuthentication);
        setWord(data, 8, configuration.writeAuthentication);
        setWord(data, 10, configuration.writeMac);
        data[12] = configuration.authenticationWithMac ? 0x01 : 0x00;
    }
    // Checked before the write, that can't be undone
    EXCEPTION_ASSERT_WITH_LOG(
        systemWritable || std::equal(data.begin() + 2, data.begin() + 6, current.begin() + 2),
        CardException, "The card is issued: only the rights of the blocks can change.");
    commands_->write(FELICA_CODE_NDEF_WRITE, BLOCK_MC, data);
    EXCEPTION_ASSERT_WITH_LOG(readBlock(BLOCK_MC) == data, CardException,
                              "The card didn't accept the whole configuration: what is "
                              "closed can't be opened again.");
}
}

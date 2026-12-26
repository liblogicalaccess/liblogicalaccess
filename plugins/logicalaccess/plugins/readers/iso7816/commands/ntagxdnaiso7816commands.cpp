/**
 * \file ntagxdnaiso7816commands.cpp
 * \brief Commands of the NTAG X DNA.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/ntagxdnaiso7816commands.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
constexpr unsigned char INS_MANAGE_KEY_PAIR      = 0x46;
constexpr unsigned char INS_MANAGE_CA_ROOT_KEY   = 0x48;
constexpr unsigned char INS_GENERAL_AUTHENTICATE = 0x86;
constexpr unsigned char INS_CREATE_COUNTER_FILE  = 0xD0;
constexpr unsigned char INS_GET_FILE_COUNTERS    = 0xF6;
constexpr unsigned char INS_INCREMENT_COUNTER    = 0xF8;
constexpr unsigned char P1_SIGMA_I               = 0x01;

constexpr unsigned char AES128_MASTER_KEY = 0x80;
constexpr unsigned char NO_KEY            = 0xFF;

void appendUInt16(ByteVector &data, std::uint16_t value)
{
    data.push_back(static_cast<unsigned char>(value & 0xFF));
    data.push_back(static_cast<unsigned char>(value >> 8));
}

void appendUInt32(ByteVector &data, std::uint32_t value)
{
    appendUInt16(data, static_cast<std::uint16_t>(value & 0xFFFF));
    appendUInt16(data, static_cast<std::uint16_t>(value >> 16));
}
}

NTAGXDNAISO7816Commands::NTAGXDNAISO7816Commands()
    : NTAGDNAISO7816Commands(CMD_NTAGXDNAISO7816)
{
}

void NTAGXDNAISO7816Commands::changeKey(unsigned char keyno, std::shared_ptr<DESFireKey> newkey)
{
    if (keyno != 0)
    {
        NTAGDNAISO7816Commands::changeKey(keyno, newkey);
        return;
    }

    // As at the card level of a DESFire, the type of the key 0 is in its number.
    const auto crypto = getDESFireChip()->getCrypto();
    crypto->setKey(crypto->d_currentAid, 0, AES128_MASTER_KEY, crypto->getKey(0, 0));
    NTAGDNAISO7816Commands::changeKey(AES128_MASTER_KEY, newkey);
    crypto->setKey(crypto->d_currentAid, 0, 0, newkey);
}

void NTAGXDNAISO7816Commands::setFailedAuthenticationLimit(bool, std::uint16_t, std::uint16_t)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "The NTAG X DNA doesn't have this limit of authentications.");
}

void NTAGXDNAISO7816Commands::setStrongBackModulation(bool)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "The NTAG X DNA doesn't have this setting.");
}

bool NTAGXDNAISO7816Commands::performECCOriginalityCheck()
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "The origin of a NTAG X DNA is verified with SIGMA-I.");
}

ByteVector NTAGXDNAISO7816Commands::authenticateSigmaI(const SigmaIParameters &parameters)
{
    const auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
    EXCEPTION_ASSERT_WITH_LOG(crypto, LibLogicalAccessException,
                              "The chip doesn't have the secure messaging of DESFire EV2.");

    SigmaIHandshake handshake(parameters);
    crypto->invalidateAuthentication();
    ByteVector message = handshake.next({});
    while (!message.empty())
        message = handshake.next(sendSigmaIMessage(parameters.certificateRepository, message));

    crypto->initializeSecureMessagingState();
    crypto->setTI(ByteVector(4));
    crypto->setCmdCtr(0);
    crypto->d_sessionKey    = handshake.getSessionKeys().encKey;
    crypto->d_macSessionKey = handshake.getSessionKeys().macKey;
    crypto->d_auth_method   = CM_EV2;
    crypto->d_mac_size      = 8;
    // No AES key is authenticated, so changeKey() always needs the old one.
    crypto->d_currentKeyNo = NO_KEY;
    return handshake.getCardCertificate();
}

ByteVector NTAGXDNAISO7816Commands::sendSigmaIMessage(unsigned char repository,
                                                      const ByteVector &message)
{
    // The certificates don't fit in a short command or answer.
    const bool certificate = message[0] == 0xA2 || message[0] == 0xA3;
    const auto adapter     = getISO7816ReaderCardAdapter();
    const ISO7816Response response =
        certificate
            ? adapter->sendExtendedAPDUCommand(0x00, INS_GENERAL_AUTHENTICATE, P1_SIGMA_I,
                                               repository,
                                               static_cast<unsigned short>(message.size()),
                                               message, 0)
            : adapter->sendAPDUCommand(0x00, INS_GENERAL_AUTHENTICATE, P1_SIGMA_I, repository,
                                       static_cast<unsigned char>(message.size()), message, 0);
    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                              LibLogicalAccessException,
                              "The card refused the SIGMA-I authentication.");
    return response.getData();
}

ByteVector NTAGXDNAISO7816Commands::manageKeyPair(unsigned char keyno,
                                                  DUOXManageKeyPairOption option,
                                                  CurveID curve, std::uint16_t policy,
                                                  unsigned char writeAccess,
                                                  std::uint32_t usageLimit,
                                                  const ByteVector &privateKey)
{
    const bool import = option == DUOXManageKeyPairOption::ImportPrivateKey;
    EXCEPTION_ASSERT_WITH_LOG(privateKey.size() == (import ? 32 : 0), LibLogicalAccessException,
                              "A private key has 32 bytes, and is only for an import.");

    ByteVector header = {keyno, static_cast<unsigned char>(option),
                         static_cast<unsigned char>(curve)};
    appendUInt16(header, policy);
    header.push_back(writeAccess);
    appendUInt32(header, usageLimit);
    const ByteVector publicKey = transmitProtected(INS_MANAGE_KEY_PAIR, header, privateKey);
    EXCEPTION_ASSERT_WITH_LOG(option != DUOXManageKeyPairOption::GenerateKeyPair ||
                                  (publicKey.size() == 65 && publicKey[0] == 0x04),
                              LibLogicalAccessException, "Invalid public key from the card.");
    return publicKey;
}

void NTAGXDNAISO7816Commands::manageCARootKey(unsigned char keyno, CurveID curve,
                                              std::uint16_t accessRights,
                                              unsigned char writeAccess,
                                              const ByteVector &publicKey,
                                              const ByteVector &issuer)
{
    EXCEPTION_ASSERT_WITH_LOG(publicKey.size() == 65 && publicKey[0] == 0x04,
                              LibLogicalAccessException,
                              "The public key must be 04h, then x and y.");
    // Encrypted with its padding and its MAC, after the header
    constexpr size_t MAX_ISSUER_LENGTH = 157;
    EXCEPTION_ASSERT_WITH_LOG(issuer.size() <= MAX_ISSUER_LENGTH, LibLogicalAccessException,
                              "The name of the issuer is too long.");

    ByteVector header = {keyno, static_cast<unsigned char>(curve)};
    appendUInt16(header, accessRights);
    header.insert(header.end(), {writeAccess, 0x00, 0x00});
    ByteVector data = publicKey;
    data.push_back(static_cast<unsigned char>(issuer.size()));
    data.insert(data.end(), issuer.begin(), issuer.end());
    transmitProtected(INS_MANAGE_CA_ROOT_KEY, header, data);
}

void NTAGXDNAISO7816Commands::createCounterFile(unsigned char fileno, EncryptionMode comSettings,
                                                const DESFireAccessRights &accessRights,
                                                std::uint32_t value)
{
    ByteVector header = {fileno, static_cast<unsigned char>(comSettings)};
    BufferHelper::setUShort(header, AccessRightsInMemory(accessRights));
    appendUInt32(header, value);
    transmitProtected(INS_CREATE_COUNTER_FILE, header, {});
}

std::uint32_t NTAGXDNAISO7816Commands::getCounter(unsigned char fileno, EncryptionMode mode)
{
    const ByteVector data = transmitProtected(INS_GET_FILE_COUNTERS, {fileno}, {}, mode);
    EXCEPTION_ASSERT_WITH_LOG(data.size() == 4, LibLogicalAccessException,
                              "Invalid response for GetFileCounters.");
    return static_cast<std::uint32_t>(data[0]) | static_cast<std::uint32_t>(data[1]) << 8 |
           static_cast<std::uint32_t>(data[2]) << 16 | static_cast<std::uint32_t>(data[3]) << 24;
}

void NTAGXDNAISO7816Commands::incrementCounter(unsigned char fileno, std::uint32_t value,
                                               EncryptionMode mode)
{
    ByteVector data;
    appendUInt32(data, value);
    transmitProtected(INS_INCREMENT_COUNTER, {fileno}, data, mode);
}
}

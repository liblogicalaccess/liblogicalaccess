/**
 * \file securedynamicmessaging.cpp
 * \brief Secure Dynamic Messaging (SDM), also named SUN, of DESFire EV3, DUOX and NTAG DNA.
 */

#include <logicalaccess/plugins/cards/desfire/securedynamicmessaging.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/crypto/signature_helper.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>

#include <openssl/crypto.h>
#include <openssl/sha.h>

#include <algorithm>
#include <cctype>

namespace logicalaccess
{
namespace
{
constexpr std::size_t AES_BLOCK_SIZE   = 16;
constexpr std::size_t MAC_SIZE         = 8;
constexpr std::size_t SIGNATURE_SIZE   = 64;
constexpr std::size_t UID_SIZE         = 7;
constexpr std::size_t LONG_UID_SIZE    = 10;
constexpr std::size_t COUNTER_SIZE     = 3;
constexpr unsigned char TAG_UID        = 0x80;
constexpr unsigned char TAG_COUNTER    = 0x40;
constexpr unsigned char TAG_UID_LENGTH = 0x0F;

void appendUInt24(ByteVector &data, unsigned int value)
{
    EXCEPTION_ASSERT_WITH_LOG(value <= 0xFFFFFF, LibLogicalAccessException,
                              "An SDM offset, length or limit has 3 bytes.");
    data.push_back(static_cast<unsigned char>(value & 0xFF));
    data.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
    data.push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
}

ByteVector encodeCounter(const SDMPICCData &piccData)
{
    ByteVector counter;
    if (piccData.hasReadCounter)
        appendUInt24(counter, piccData.readCounter);
    return counter;
}

void requireAES128(const std::shared_ptr<Key> &key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getLength() == AES_BLOCK_SIZE,
                              LibLogicalAccessException, "SDM requires an AES-128 key.");
}

/// The session key for a counter and a UID: only valid for one read.
std::shared_ptr<Key> deriveSessionKey(const std::shared_ptr<Key> &fileReadKey,
                                      const SDMPICCData &piccData, const ByteVector &label)
{
    requireAES128(fileReadKey);
    ByteVector vector = label;
    vector.insert(vector.end(), {0x00, 0x01, 0x00, 0x80});
    vector.insert(vector.end(), piccData.uid.begin(), piccData.uid.end());
    const ByteVector counter = encodeCounter(piccData);
    vector.insert(vector.end(), counter.begin(), counter.end());
    vector.resize((vector.size() + AES_BLOCK_SIZE - 1) / AES_BLOCK_SIZE * AES_BLOCK_SIZE);

    ByteVector derived = AESCryptoService().aes_cmac(vector, fileReadKey);
    const security::SecureZeroGuard guard{&derived};
    return std::make_shared<AES128Key>(derived);
}

/// Add a parameter to the URL, with a placeholder, and return where its value is in the file.
unsigned int appendParameter(std::string &uri, const std::string &name, std::size_t length)
{
    uri += name + "=";
    const auto offset =
        static_cast<unsigned int>(SecureDynamicMessaging::NDEF_URI_OFFSET + uri.size());
    uri += std::string(length, '0');
    return offset;
}

/// Find the hexadecimal value of a parameter. The search starts from the end: the parameters
/// of the card are the last ones.
bool findParameter(const std::string &uri, const std::string &name, std::size_t size,
                   ByteVector &value, std::size_t *position = nullptr)
{
    std::size_t found = uri.rfind(name + "=");
    while (found != std::string::npos && found > 0 && uri[found - 1] != '?' &&
           uri[found - 1] != '&')
        found = uri.rfind(name + "=", found - 1);
    if (found == std::string::npos || found == 0)
        return false;

    const std::size_t start = found + name.size() + 1;
    const std::size_t end   = (std::min)(uri.find('&', start), uri.size());
    const std::string text  = uri.substr(start, end - start);
    if (text.size() != 2 * size || !std::all_of(text.begin(), text.end(), [](unsigned char c) {
            return std::isxdigit(c) != 0;
        }))
        return false;

    value = BufferHelper::fromHexString(text);
    if (position)
        *position = start;
    return true;
}

/// Read the UID and the counter of a URL. False if they are missing or malformed.
bool readPICCData(const std::string &uri, const SDMUriParameters &parameters,
                  const std::shared_ptr<Key> &metaReadKey, SDMPICCData &piccData)
{
    ByteVector value;
    if (!parameters.piccData.empty())
    {
        if (!findParameter(uri, parameters.piccData, AES_BLOCK_SIZE, value))
            return false;
        try
        {
            piccData = SecureDynamicMessaging::decryptPICCData(metaReadKey, value);
        }
        catch (const LibLogicalAccessException &e)
        {
            // A wrong key is a programming error, but a forged URL is not.
            requireAES128(metaReadKey);
            LOG(LogLevel::INFOS) << "Invalid SDM URL: " << e.what();
            return false;
        }
        return true;
    }

    if (!parameters.uid.empty() && !findParameter(uri, parameters.uid, UID_SIZE, piccData.uid))
        return false;
    if (!parameters.readCounter.empty())
    {
        if (!findParameter(uri, parameters.readCounter, COUNTER_SIZE, value))
            return false;
        // In clear, the counter starts with its most significant byte.
        piccData.hasReadCounter = true;
        piccData.readCounter    = static_cast<std::uint32_t>(value[0]) << 16 |
                               static_cast<std::uint32_t>(value[1]) << 8 | value[2];
    }
    return true;
}
}

constexpr unsigned int SecureDynamicMessaging::NDEF_URI_OFFSET;

ByteVector SDMConfiguration::encode() const
{
    const bool plainPICCData     = metaReadKey == AR_FREE;
    const bool encryptedPICCData = metaReadKey != AR_FREE && metaReadKey != AR_NEVER;
    const bool authenticated     = fileReadKey != AR_NEVER || signatureKey != AR_NEVER;

    ByteVector data;
    data.push_back(static_cast<unsigned char>(
        (mirrorUID ? 0x80 : 0x00) | (mirrorReadCounter ? 0x40 : 0x00) |
        (limitReadCounter ? 0x20 : 0x00) | (encryptFileData ? 0x10 : 0x00) |
        (mirrorGPIOStatus ? 0x08 : 0x00) | (asciiEncoding ? 0x01 : 0x00)));

    const DESFireAccessRights rights = {metaReadKey, fileReadKey, signatureKey, counterReadKey};
    BufferHelper::setUShort(data, AccessRightsInMemory(rights));

    // The card expects only the fields that the options and the keys use, in this order.
    if (mirrorUID && plainPICCData)
        appendUInt24(data, uidOffset);
    if (mirrorReadCounter && plainPICCData)
        appendUInt24(data, readCounterOffset);
    if (encryptedPICCData)
        appendUInt24(data, piccDataOffset);
    if (mirrorGPIOStatus)
        appendUInt24(data, gpioStatusOffset);
    if (authenticated)
        appendUInt24(data, macInputOffset);
    if (encryptFileData && fileReadKey != AR_NEVER)
    {
        appendUInt24(data, encOffset);
        appendUInt24(data, encLength);
    }
    if (authenticated)
        appendUInt24(data, macOffset);
    if (limitReadCounter)
        appendUInt24(data, readCounterLimit);
    return data;
}

SDMUri SecureDynamicMessaging::createUri(const std::string &baseUri,
                                         const SDMUriParameters &parameters)
{
    SDMUri result;
    std::string &uri         = result.uri;
    SDMConfiguration &config = result.configuration;

    uri = baseUri;
    if (uri.find('?') == std::string::npos)
        uri += "?";

    const bool encrypted = !parameters.piccData.empty();
    if (!parameters.uid.empty())
    {
        config.uidOffset = appendParameter(uri, parameters.uid, 2 * UID_SIZE);
        uri += "&";
    }
    if (encrypted)
    {
        config.piccDataOffset = appendParameter(uri, parameters.piccData, 2 * AES_BLOCK_SIZE);
        uri += "&";
    }
    if (!parameters.readCounter.empty())
    {
        config.readCounterOffset = appendParameter(uri, parameters.readCounter, 2 * COUNTER_SIZE);
        uri += "&";
    }
    const bool isSigned = parameters.signatureKey != AR_NEVER;
    if (!parameters.mac.empty())
        config.macOffset = appendParameter(uri, parameters.mac,
                                           2 * (isSigned ? SIGNATURE_SIZE : MAC_SIZE));

    config.mirrorUID         = encrypted || !parameters.uid.empty();
    config.mirrorReadCounter = encrypted || !parameters.readCounter.empty();
    config.metaReadKey       = encrypted ? AR_KEY2
                               : config.mirrorUID || config.mirrorReadCounter ? AR_FREE
                                                                              : AR_NEVER;
    config.fileReadKey    = isSigned ? AR_NEVER : AR_KEY1;
    config.signatureKey   = parameters.signatureKey;
    config.counterReadKey = AR_FREE;
    config.macInputOffset = NDEF_URI_OFFSET;
    return result;
}

SDMPICCData SecureDynamicMessaging::decryptPICCData(std::shared_ptr<Key> metaReadKey,
                                                    const ByteVector &encrypted)
{
    requireAES128(metaReadKey);
    EXCEPTION_ASSERT_WITH_LOG(encrypted.size() == AES_BLOCK_SIZE, LibLogicalAccessException,
                              "The encrypted PICCData has 16 bytes.");

    const ByteVector clear = AESCryptoService().aes_decrypt(encrypted, {}, metaReadKey);
    EXCEPTION_ASSERT_WITH_LOG(clear.size() == AES_BLOCK_SIZE, LibLogicalAccessException,
                              "Unexpected length of the decrypted PICCData.");

    const unsigned char tag     = clear[0];
    const std::size_t uidLength = tag & TAG_UID_LENGTH;
    const bool hasUID           = (tag & TAG_UID) != 0;
    EXCEPTION_ASSERT_WITH_LOG(
        (tag & 0x30) == 0 &&
            (hasUID ? uidLength == UID_SIZE || uidLength == LONG_UID_SIZE : uidLength == 0),
        LibLogicalAccessException, "Invalid PICCData, the key is probably wrong.");

    SDMPICCData piccData;
    auto position = clear.begin() + 1;
    if (hasUID)
    {
        piccData.uid.assign(position, position + uidLength);
        position += uidLength;
    }
    if ((tag & TAG_COUNTER) != 0)
    {
        piccData.hasReadCounter = true;
        piccData.readCounter    = static_cast<std::uint32_t>(position[0]) |
                               static_cast<std::uint32_t>(position[1]) << 8 |
                               static_cast<std::uint32_t>(position[2]) << 16;
    }
    return piccData;
}

ByteVector SecureDynamicMessaging::computeMAC(std::shared_ptr<Key> fileReadKey,
                                              const SDMPICCData &piccData,
                                              const ByteVector &input)
{
    const auto sessionKey = deriveSessionKey(fileReadKey, piccData, {0x3C, 0xC3});
    return DESFireEV2Crypto::truncateMAC(AESCryptoService().aes_cmac(input, sessionKey));
}

ByteVector SecureDynamicMessaging::decryptFileData(std::shared_ptr<Key> fileReadKey,
                                                   const SDMPICCData &piccData,
                                                   const ByteVector &encrypted)
{
    EXCEPTION_ASSERT_WITH_LOG(!encrypted.empty() && encrypted.size() % AES_BLOCK_SIZE == 0,
                              LibLogicalAccessException,
                              "The encrypted file data is a multiple of 16 bytes.");

    const auto sessionKey = deriveSessionKey(fileReadKey, piccData, {0xC3, 0x3C});
    ByteVector counter    = encodeCounter(piccData);
    counter.resize(AES_BLOCK_SIZE);
    AESCryptoService aes;
    const ByteVector iv = aes.aes_encrypt(counter, {}, sessionKey);
    return aes.aes_decrypt(encrypted, iv, sessionKey);
}

bool SecureDynamicMessaging::verifyUri(const std::string &uri, const SDMUriParameters &parameters,
                                       std::shared_ptr<Key> metaReadKey,
                                       std::shared_ptr<Key> fileReadKey, SDMPICCData &piccData)
{
    EXCEPTION_ASSERT_WITH_LOG(!parameters.mac.empty(), LibLogicalAccessException,
                              "A URL without MAC cannot be verified.");

    ByteVector mac;
    std::size_t macPosition = 0;
    if (!findParameter(uri, parameters.mac, MAC_SIZE, mac, &macPosition))
        return false;

    SDMPICCData read;
    if (!readPICCData(uri, parameters, metaReadKey, read))
        return false;

    const ByteVector input(uri.begin(), uri.begin() + macPosition);
    const ByteVector expected = computeMAC(fileReadKey, read, input);
    if (expected.size() != mac.size() ||
        CRYPTO_memcmp(expected.data(), mac.data(), mac.size()) != 0)
        return false;

    piccData = read;
    return true;
}

bool SecureDynamicMessaging::verifySignedUri(const std::string &uri,
                                             const SDMUriParameters &parameters,
                                             std::shared_ptr<Key> metaReadKey,
                                             CurveID curve, const ByteVector &publicKey,
                                             SDMPICCData &piccData)
{
    EXCEPTION_ASSERT_WITH_LOG(!parameters.mac.empty(), LibLogicalAccessException,
                              "A URL without signature cannot be verified.");

    ByteVector signature;
    std::size_t position = 0;
    SDMPICCData read;
    if (!findParameter(uri, parameters.mac, SIGNATURE_SIZE, signature, &position) ||
        !readPICCData(uri, parameters, metaReadKey, read))
        return false;

    ByteVector hash(SHA256_DIGEST_LENGTH);
    SHA256(reinterpret_cast<const unsigned char *>(uri.data()), position, hash.data());
    const std::string curveName =
        curve == CurveID::NIST_P256 ? "prime256v1" : "brainpoolP256r1";
    if (!SignatureHelper::verify_ecdsa(curveName, hash, signature, publicKey))
        return false;

    piccData = read;
    return true;
}
}

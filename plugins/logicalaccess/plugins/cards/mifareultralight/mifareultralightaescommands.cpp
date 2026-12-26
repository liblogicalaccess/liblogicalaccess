/**
 * \file mifareultralightaescommands.cpp
 * \brief Mifare Ultralight AES commands.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaescommands.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/crypto/signature_helper.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <algorithm>

namespace logicalaccess
{
namespace
{
constexpr int CONFIGURATION_PAGE   = 0x29;
constexpr int LOCK_KEYS_PAGE       = 0x2D;
constexpr int KEYS_PAGE            = 0x30;
constexpr size_t PAGE_SIZE_BYTES   = 4;
constexpr size_t BLOCK_SIZE        = 16;
constexpr size_t MAC_SIZE          = 8;
constexpr size_t SIGNATURE_SIZE    = 48;

ByteVector concat(ByteVector first, const ByteVector &second)
{
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

ByteVector rotateLeft(ByteVector data)
{
    std::rotate(data.begin(), data.begin() + 1, data.end());
    return data;
}

/// MF0AES(H)20 data sheet, section 8.8.1.
ByteVector deriveSessionKey(const ByteVector &key, const ByteVector &rndA,
                            const ByteVector &rndB)
{
    ByteVector input = {0x5A, 0xA5, 0x00, 0x01, 0x00, 0x80, rndA[0], rndA[1]};
    for (size_t i = 0; i < 6; ++i)
        input.push_back(rndA[2 + i] ^ rndB[i]);
    input.insert(input.end(), rndB.begin() + 6, rndB.end());
    input.insert(input.end(), rndA.begin() + 8, rndA.end());
    return openssl::CMACCrypto::cmac(key, "aes", input);
}
}

constexpr unsigned char MifareUltralightAESConfiguration::NO_PROTECTION;

MifareUltralightAESConfiguration
MifareUltralightAESConfiguration::decode(const ByteVector &pages)
{
    EXCEPTION_ASSERT_WITH_LOG(pages.size() >= 2 * PAGE_SIZE_BYTES, std::invalid_argument,
                              "The settings take two pages.");
    MifareUltralightAESConfiguration configuration;
    configuration.randomID             = (pages[0] & 0x01) != 0;
    configuration.secureMessaging      = (pages[0] & 0x02) != 0;
    configuration.protectedFrom        = pages[3];
    configuration.protectReading       = (pages[4] & 0x80) != 0;
    configuration.lockConfiguration    = (pages[4] & 0x40) != 0;
    configuration.freeCounterIncrement = (pages[4] & 0x08) != 0;
    configuration.freeCounterRead      = (pages[4] & 0x04) != 0;
    configuration.virtualCardType      = pages[5];
    configuration.failedAuthenticationLimit =
        static_cast<uint16_t>(pages[6] | ((pages[7] & 0x03) << 8));
    return configuration;
}

ByteVector MifareUltralightAESConfiguration::encode() const
{
    EXCEPTION_ASSERT_WITH_LOG(failedAuthenticationLimit <= 0x3FE, std::invalid_argument,
                              "The limit of failed authentications is 1022 at most.");
    ByteVector pages(2 * PAGE_SIZE_BYTES, 0x00);
    pages[0] = static_cast<unsigned char>((randomID ? 0x01 : 0) | (secureMessaging ? 0x02 : 0));
    pages[3] = protectedFrom;
    pages[4] = static_cast<unsigned char>(
        (protectReading ? 0x80 : 0) | (lockConfiguration ? 0x40 : 0) |
        (freeCounterIncrement ? 0x08 : 0) | (freeCounterRead ? 0x04 : 0));
    pages[5] = virtualCardType;
    pages[6] = static_cast<unsigned char>(failedAuthenticationLimit & 0xFF);
    pages[7] = static_cast<unsigned char>(failedAuthenticationLimit >> 8);
    return pages;
}

ByteVector MifareUltralightAESCommands::generateRandom()
{
    ByteVector random(BLOCK_SIZE);
    EXCEPTION_ASSERT_WITH_LOG(
        RAND_bytes(random.data(), static_cast<int>(random.size())) == 1,
        LibLogicalAccessException, "Cannot retrieve cryptographically strong bytes");
    return random;
}

void MifareUltralightAESCommands::resetSession()
{
    security::secureZeroBuffer(d_sessionKey);
    d_sessionKey.clear();
    d_commandCounter = 0;
}

void MifareUltralightAESCommands::authenticate(std::shared_ptr<AES128Key> key,
                                               MifareUltralightAESKeyNumber number,
                                               bool secureMessaging)
{
    ByteVector value(AES128_KEY_SIZE, 0x00);
    const security::SecureZeroGuard guard({&value});
    if (key && !key->isEmpty())
    {
        EXCEPTION_ASSERT_WITH_LOG(
            std::dynamic_pointer_cast<ComputerMemoryKeyStorage>(key->getKeyStorage()),
            LibLogicalAccessException,
            "Mifare Ultralight AES only supports keys in the memory of the computer.");
        value = key->getData();
    }

    resetSession();
    startExchanges();
    try
    {
        authenticate(value, number, secureMessaging);
    }
    catch (const std::exception &)
    {
        stopExchanges();
        throw;
    }
    stopExchanges();
}

void MifareUltralightAESCommands::authenticate(const ByteVector &key,
                                               MifareUltralightAESKeyNumber number,
                                               bool secureMessaging)
{
    ByteVector answer = sendRawCommand({0x1A, static_cast<unsigned char>(number)});
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == 1 + BLOCK_SIZE && answer[0] == 0xAF,
                              CardException, "The card refused to start the authentication.");

    // Every message starts with a null initialization vector.
    const ByteVector rndB =
        AESHelper::AESDecrypt(ByteVector(answer.begin() + 1, answer.end()), key, {});
    const ByteVector rndA = generateRandom();
    answer                = sendRawCommand(
        concat({0xAF}, AESHelper::AESEncrypt(concat(rndA, rotateLeft(rndB)), key, {})));
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == 1 + BLOCK_SIZE && answer[0] == 0x00,
                              CardException, "Authentication failed: the key is wrong.");
    EXCEPTION_ASSERT_WITH_LOG(
        AESHelper::AESDecrypt(ByteVector(answer.begin() + 1, answer.end()), key, {}) ==
            rotateLeft(rndA),
        CardException, "Authentication failed: the card doesn't know the key.");

    if (secureMessaging)
        d_sessionKey = deriveSessionKey(key, rndA, rndB);
}

ByteVector MifareUltralightAESCommands::computeMAC(const ByteVector &data) const
{
    const ByteVector input =
        concat({static_cast<unsigned char>(d_commandCounter & 0xFF),
                static_cast<unsigned char>(d_commandCounter >> 8)},
               data);
    const ByteVector full = openssl::CMACCrypto::cmac(d_sessionKey, "aes", input);
    ByteVector mac;
    for (size_t i = 1; i < full.size(); i += 2)
        mac.push_back(full[i]);
    return mac;
}

ByteVector MifareUltralightAESCommands::exchange(const ByteVector &data)
{
    if (!hasSecureSession())
        return sendRawCommand(data);

    try
    {
        // The counter goes up for the command, then for the answer.
        EXCEPTION_ASSERT_WITH_LOG(d_commandCounter < 0xFFFE, LibLogicalAccessException,
                                  "Too many commands in this session: authenticate again.");
        const ByteVector answer = sendRawCommand(concat(data, computeMAC(data)));
        ++d_commandCounter;
        EXCEPTION_ASSERT_WITH_LOG(answer.size() >= MAC_SIZE, CardException,
                                  "The card refused the command.");
        const ByteVector content(answer.begin(), answer.end() - MAC_SIZE);
        const ByteVector mac(answer.end() - MAC_SIZE, answer.end());
        EXCEPTION_ASSERT_WITH_LOG(
            CRYPTO_memcmp(computeMAC(content).data(), mac.data(), MAC_SIZE) == 0, CardException, "The MAC of the answer is wrong.");
        ++d_commandCounter;
        return content;
    }
    catch (const std::exception &)
    {
        // The card has left the session too.
        resetSession();
        throw;
    }
}

ByteVector MifareUltralightAESCommands::readProtectedPages(int page)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 0xFF, std::invalid_argument,
                              "Wrong page number.");
    const ByteVector answer = exchange({0x30, static_cast<unsigned char>(page)});
    checkAnswerSize(answer, 4 * PAGE_SIZE_BYTES);
    return answer;
}

void MifareUltralightAESCommands::writeProtectedPage(int page, const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(page >= 0 && page <= 0xFF && data.size() == PAGE_SIZE_BYTES,
                              std::invalid_argument, "A page is 4 bytes long.");
    exchangeForAck(concat({0xA2, static_cast<unsigned char>(page)}, data),
                   "The card refused to write the page.");
}

void MifareUltralightAESCommands::changeKey(std::shared_ptr<AES128Key> key,
                                            MifareUltralightAESKeyNumber number)
{
    EXCEPTION_ASSERT_WITH_LOG(number != MifareUltralightAESKeyNumber::Originality,
                              std::invalid_argument, "The originality key can't be changed.");
    if (!key || key->isEmpty())
        return;
    EXCEPTION_ASSERT_WITH_LOG(
        std::dynamic_pointer_cast<ComputerMemoryKeyStorage>(key->getKeyStorage()),
        LibLogicalAccessException,
        "Mifare Ultralight AES only supports keys in the memory of the computer.");

    // The card stores the last byte of the key first.
    ByteVector value = key->getData();
    std::reverse(value.begin(), value.end());
    const int first = KEYS_PAGE + 4 * static_cast<int>(number);
    for (int i = 0; i < 4; ++i)
        writeProtectedPage(first + i, ByteVector(value.begin() + i * PAGE_SIZE_BYTES,
                                                 value.begin() + (i + 1) * PAGE_SIZE_BYTES));
    security::secureZeroBuffer(value);
}

void MifareUltralightAESCommands::lockKeys(bool dataProtection, bool uidRetrieval, bool locks)
{
    // The card keeps the bits that are already set.
    ByteVector page(PAGE_SIZE_BYTES, 0x00);
    page[0] = static_cast<unsigned char>((uidRetrieval ? 0x80 : 0) |
                                         (dataProtection ? 0x40 : 0) | (locks ? 0x20 : 0));
    writeProtectedPage(LOCK_KEYS_PAGE, page);
}

MifareUltralightAESConfiguration MifareUltralightAESCommands::readConfiguration()
{
    return MifareUltralightAESConfiguration::decode(readProtectedPages(CONFIGURATION_PAGE));
}

void MifareUltralightAESCommands::writeConfiguration(
    const MifareUltralightAESConfiguration &configuration)
{
    const ByteVector pages = configuration.encode();
    // The second page first: the first one may protect both.
    writeProtectedPage(CONFIGURATION_PAGE + 1,
                       ByteVector(pages.begin() + PAGE_SIZE_BYTES, pages.end()));
    writeProtectedPage(CONFIGURATION_PAGE,
                       ByteVector(pages.begin(), pages.begin() + PAGE_SIZE_BYTES));
}

ByteVector MifareUltralightAESCommands::readUID()
{
    const ByteVector pages = readProtectedPages(0);
    // The fourth byte is a check byte.
    return concat(ByteVector(pages.begin(), pages.begin() + 3),
                  ByteVector(pages.begin() + 4, pages.begin() + 8));
}

ByteVector MifareUltralightAESCommands::readSignature()
{
    const ByteVector signature = exchange({0x3C, 0x00});
    checkAnswerSize(signature, SIGNATURE_SIZE);
    return signature;
}

bool MifareUltralightAESCommands::checkOriginality()
{
    const ByteVector uid = readUID();
    return verifySignature(uid, readSignature());
}

bool MifareUltralightAESCommands::verifySignature(const ByteVector &uid,
                                                  const ByteVector &signature)
{
    // NXP AN13452, section 6.1.2.
    static const ByteVector publicKey =
        BufferHelper::fromHexString("0453BF8C49B7BD9FE3207A91513B9C1D238ECAB07186B772104AB5"
                                    "35F7D3AE63CF7C7F3DD0D169DA3E99E43C6399621A86");
    return SignatureHelper::verify_ecdsa("prime192v1", uid, signature, publicKey);
}

void MifareUltralightAESCommands::writeSignature(const ByteVector &signature)
{
    EXCEPTION_ASSERT_WITH_LOG(signature.size() == SIGNATURE_SIZE, std::invalid_argument,
                              "The signature must be 48 bytes long.");
    for (size_t i = 0; i < SIGNATURE_SIZE / PAGE_SIZE_BYTES; ++i)
    {
        const auto begin = signature.begin() + i * PAGE_SIZE_BYTES;
        exchangeForAck(concat({0xA9, static_cast<unsigned char>(i)},
                              ByteVector(begin, begin + PAGE_SIZE_BYTES)),
                       "The card refused to write the signature.");
    }
}

void MifareUltralightAESCommands::lockSignature(SignatureLock lock)
{
    exchangeForAck({0xAC, static_cast<unsigned char>(lock)},
                   "The card refused to change the lock of the signature.");
}
}

#include <gtest/gtest.h>

#include <logicalaccess/plugins/cards/desfire/transactionmaccrypto.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/duox/duoxcrypto.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/myexception.hpp>

#include <array>
#include <algorithm>
#include <cstdint>

using namespace logicalaccess;

namespace
{

ByteVector makeKey()
{
    return {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
            0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};
}

ByteVector makeRndB()
{
    return {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
            0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
}

ByteVector makeAES256Key()
{
    return {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
            0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
            0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};
}

ByteVector makeUID()
{
    return {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
}

ByteVector makeUID(std::size_t size)
{
    EXCEPTION_ASSERT_WITH_LOG(size == 4 || size == 7 || size == 10,
        LibLogicalAccessException, "Test UID size must be 4, 7 or 10 bytes.");

    ByteVector uid(size);

    for (std::size_t i = 0; i < size; ++i)
        uid[i] = static_cast<std::uint8_t>(0x04 + i);

    return uid;
}

TransactionManagement::TransactionCounter makeTMC()
{
    return {0x01, 0x00, 0x00, 0x00};
}

} // namespace

namespace
{
class ExternalAESStorage : public KeyStorage
{
  public:
    explicit ExternalAESStorage(ByteVector secret) : secret_(std::move(secret)) {}
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "ExternalAESStorage"; }
    bool supportsAES() const override { return true; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key>) override
    {
        ++encryptions;
        return AESHelper::AESEncrypt(data, secret_, iv);
    }
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key>) override
    {
        ++decryptions;
        return AESHelper::AESDecrypt(data, secret_, iv);
    }
    int encryptions = 0;
    int decryptions = 0;
  private:
    ByteVector secret_;
};

class EV2AuthenticationCard : public DESFireEV2ISO7816Commands
{
  public:
    explicit EV2AuthenticationCard(ByteVector secret)
        : secret_(std::move(secret)), rndb_(makeRndB()) {}

    ByteVector rnda;
    bool shortChallenge = false;
    int frames = 0;

  protected:
    ISO7816Response transmit_plain(unsigned char, const ByteVector &data,
                                  unsigned char, bool) override
    {
        ++frames;
        if (frames == 1)
        {
            if (shortChallenge)
                return ISO7816Response(ByteVector(1, 0), 0x91, 0xaf);
            return ISO7816Response(AESHelper::AESEncrypt(rndb_, secret_, {}), 0x91, 0xaf);
        }
        if (frames != 2 || data.size() != 32)
            throw std::runtime_error("Unexpected authentication frame");

        ByteVector clear = AESHelper::AESDecrypt(data, secret_, {});
        rnda.assign(clear.begin(), clear.begin() + 16);
        ByteVector rotatedRndb(rndb_);
        std::rotate(rotatedRndb.begin(), rotatedRndb.begin() + 1, rotatedRndb.end());
        if (!std::equal(rotatedRndb.begin(), rotatedRndb.end(), clear.begin() + 16))
            throw std::runtime_error("Invalid card challenge response");
        ByteVector rotatedRnda(rnda);
        std::rotate(rotatedRnda.begin(), rotatedRnda.begin() + 1, rotatedRnda.end());
        ByteVector response = {1, 2, 3, 4};
        response.insert(response.end(), rotatedRnda.begin(), rotatedRnda.end());
        response.resize(32, 0);
        return ISO7816Response(AESHelper::AESEncrypt(response, secret_, {}), 0x91, 0);
    }

  private:
    ByteVector secret_;
    ByteVector rndb_;
};

class DUOXNonFirstCard : public DUOXISO7816Commands
{
  public:
    explicit DUOXNonFirstCard(ByteVector secret) : secret_(std::move(secret)) {}
    ByteVector rnda;
    int frames = 0;

  protected:
    ISO7816Response transmit_plain(unsigned char, const ByteVector &data,
                                   unsigned char, bool) override
    {
        ++frames;
        if (frames == 1)
            return ISO7816Response(AESHelper::AESEncrypt(makeRndB(), secret_, {}), 0x91, 0xaf);
        if (frames != 2 || data.size() != 32)
            throw std::runtime_error("Unexpected DUOX authentication frame");
        const ByteVector clear = AESHelper::AESDecrypt(data, secret_, {});
        rnda.assign(clear.begin(), clear.begin() + 16);
        ByteVector rotatedRndb = makeRndB();
        std::rotate(rotatedRndb.begin(), rotatedRndb.begin() + 1, rotatedRndb.end());
        if (!std::equal(rotatedRndb.begin(), rotatedRndb.end(), clear.begin() + 16))
            throw std::runtime_error("Invalid DUOX challenge response");
        ByteVector rotatedRnda = rnda;
        std::rotate(rotatedRnda.begin(), rotatedRnda.begin() + 1, rotatedRnda.end());
        return ISO7816Response(AESHelper::AESEncrypt(rotatedRnda, secret_, {}), 0x91, 0);
    }

  private:
    ByteVector secret_;
};
}

TEST(DESFireEV2AuthenticationTest, DUOXNonFirstPreservesStateAndDerivesBothKeySizes)
{
    const ByteVector ti = {1, 2, 3, 4};
    for (const auto &secret : {makeKey(), makeAES256Key()})
    {
        for (const auto mode : {CM_EV2, CM_DUOX})
        {
            auto chip = std::make_shared<DUOXChip>();
            auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
            DUOXNonFirstCard card(secret);
            card.setChip(chip);
            crypto->initializeSecureMessagingState();
            crypto->setTI(ti);
            crypto->setCmdCtr(0x1234);
            crypto->d_auth_method = mode;
            auto key = std::make_shared<DESFireKey>();
            key->setKeyType(secret.size() == 16 ? DF_KEY_AES : DF_KEY_AES256);
            key->setData(secret);

            card.authenticateEV2NonFirst(1, key);

            const auto expected = crypto->deriveSessionKeys(secret, card.rnda, makeRndB());
            EXPECT_EQ(expected.first, crypto->d_sessionKey);
            EXPECT_EQ(expected.second, crypto->d_macSessionKey);
            EXPECT_EQ(secret.size(), crypto->d_sessionKey.size());
            EXPECT_EQ(secret.size(), crypto->d_macSessionKey.size());
            EXPECT_EQ(0x1234, crypto->getCmdCtr());
            EXPECT_EQ(mode, crypto->d_auth_method);
            EXPECT_EQ(2, card.frames);

            DUOXCrypto expectedCrypto;
            expectedCrypto.initializeSecureMessagingState();
            expectedCrypto.setTI(ti);
            expectedCrypto.setCmdCtr(0x1234);
            expectedCrypto.d_auth_method = mode;
            expectedCrypto.d_macSessionKey = expected.second;
            EXPECT_EQ(expectedCrypto.generateMAC(0x60, {}), crypto->generateMAC(0x60, {}));
        }
    }
}

TEST(DESFireEV2AuthenticationTest, AES256MemoryStorageKnownAnswers)
{
    const ByteVector secret = {0x60, 0x3d, 0xeb, 0x10, 0x15, 0xca, 0x71, 0xbe,
                               0x2b, 0x73, 0xae, 0xf0, 0x85, 0x7d, 0x77, 0x81,
                               0x1f, 0x35, 0x2c, 0x07, 0x3b, 0x61, 0x08, 0xd7,
                               0x2d, 0x98, 0x10, 0xa3, 0x09, 0x14, 0xdf, 0xf4};
    const ByteVector iv = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
                           0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
    const ByteVector plain = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
                              0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    const ByteVector cipher = {0xf5, 0x8c, 0x4c, 0x04, 0xd6, 0xe5, 0xf1, 0xba,
                               0x77, 0x9e, 0xab, 0xfb, 0x5f, 0x7b, 0xfb, 0xd6};
    const ByteVector mac = {0x02, 0x89, 0x62, 0xf6, 0x1b, 0x7b, 0xf8, 0x9e,
                            0xfc, 0x6b, 0x55, 0x1f, 0x46, 0x67, 0xd9, 0x83};
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES256);
    key->setData(secret);
    AESCryptoService aes;
    EXPECT_EQ(cipher, aes.aes_encrypt(plain, iv, key));
    EXPECT_EQ(plain, aes.aes_decrypt(cipher, iv, key));
    EXPECT_EQ(mac, aes.aes_cmac({}, key));

    key->setLength(24);
    key->setData(ByteVector(24, 0));
    EXPECT_THROW(aes.aes_encrypt(plain, iv, key), LibLogicalAccessException);
}

TEST(DESFireEV2AuthenticationTest, AES256SessionKeysUseBothCMACBlocks)
{
    const ByteVector secret = makeAES256Key();
    const ByteVector rnda = makeKey();
    const ByteVector rndb = makeRndB();
    DUOXCrypto duox;
    const auto expected = duox.deriveSessionKeys(secret, rnda, rndb);

    DESFireEV2Crypto rawCrypto;
    rawCrypto.generateSessionKey(secret, rnda, rndb);
    EXPECT_EQ(expected.first, rawCrypto.d_sessionKey);
    EXPECT_EQ(expected.second, rawCrypto.d_macSessionKey);

    auto storage = std::make_shared<ExternalAESStorage>(secret);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES256);
    key->setKeyStorage(storage);
    DESFireEV2Crypto storageCrypto;
    storageCrypto.generateSessionKey(key, rnda, rndb);
    EXPECT_EQ(expected.first, storageCrypto.d_sessionKey);
    EXPECT_EQ(expected.second, storageCrypto.d_macSessionKey);
    EXPECT_EQ(8, storage->encryptions);
}

TEST(DESFireEV2AuthenticationTest, UsesStorageOperationsWithoutExportingKey)
{
    const ByteVector secret = makeKey();
    auto storage = std::make_shared<ExternalAESStorage>(secret);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(secret);
    card.setChip(chip);

    card.authenticateEV2First(1, key);

    auto actual = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    DESFireEV2Crypto expected;
    expected.generateSessionKey(secret, card.rnda, makeRndB());
    EXPECT_EQ(expected.d_sessionKey, actual->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, actual->d_macSessionKey);
    EXPECT_EQ(CM_EV2, actual->d_auth_method);
    EXPECT_EQ(2, card.frames);
    EXPECT_EQ(2, storage->decryptions);
    EXPECT_EQ(5, storage->encryptions);
}

TEST(DESFireEV2AuthenticationTest, RejectsShortChallenge)
{
    const ByteVector secret = makeKey();
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(secret);
    card.setChip(chip);
    card.shortChallenge = true;
    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    crypto->d_sessionKey = ByteVector(16, 0x11);
    crypto->d_auth_method = CM_EV2;
    auto key = std::make_shared<DESFireKey>(secret);
    key->setKeyType(DF_KEY_AES);
    EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
    EXPECT_TRUE(crypto->d_sessionKey.empty());
    EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
}

TEST(DESFireEV2AuthenticationTest, UsesInMemoryKey)
{
    const ByteVector secret = makeKey();
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(secret);
    card.setChip(chip);
    auto key = std::make_shared<DESFireKey>(secret);
    key->setKeyType(DF_KEY_AES);
    card.authenticateEV2First(1, key);

    auto actual = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    DESFireEV2Crypto expected;
    expected.generateSessionKey(secret, card.rnda, makeRndB());
    EXPECT_EQ(expected.d_sessionKey, actual->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, actual->d_macSessionKey);
}

TEST(DESFireEV2AuthenticationTest, RejectsInvalidSessionKeyResults)
{
    DESFireEV2Crypto crypto;
    crypto.d_sessionKey = ByteVector(16, 0x11);
    crypto.d_macSessionKey = ByteVector(16, 0x22);
    int calls = 0;
    EXPECT_THROW(crypto.generateSessionKey(makeRndB(), makeRndB(),
        [&calls](const ByteVector &) {
            ++calls;
            return ByteVector(calls == 1 ? 16 : 15, 0);
        }), LibLogicalAccessException);
    EXPECT_EQ(ByteVector(16, 0x11), crypto.d_sessionKey);
    EXPECT_EQ(ByteVector(16, 0x22), crypto.d_macSessionKey);
    calls = 0;
    EXPECT_THROW(crypto.generateSessionKey(makeRndB(), makeRndB(),
        [&calls](const ByteVector &) {
            ++calls;
            return ByteVector(calls == 4 ? 15 : 16, 0);
        }, 32), LibLogicalAccessException);
    EXPECT_EQ(ByteVector(16, 0x11), crypto.d_sessionKey);
    EXPECT_EQ(ByteVector(16, 0x22), crypto.d_macSessionKey);
    EXPECT_THROW(crypto.generateSessionKey(ByteVector(15), makeRndB(),
        [](const ByteVector &) { return ByteVector(16, 0); }), LibLogicalAccessException);
    EXPECT_THROW(crypto.generateSessionKey(makeRndB(), makeRndB(),
        [](const ByteVector &) { return ByteVector(16, 0); }, 24), LibLogicalAccessException);
}

TEST(DESFireTransactionMACCryptoTest, DerivesDistinctKeys)
{
    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(makeKey(), makeTMC(), makeUID());

    EXPECT_NE(keys.macKey, keys.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, DerivationIsDeterministic)
{
    const auto key   = makeKey();
    const auto tmc   = makeTMC();
    const auto uid   = makeUID();

    const auto first  = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    EXPECT_EQ(first.macKey, second.macKey);
    EXPECT_EQ(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, CounterChangesDerivedKeys)
{
    const auto key = makeKey();
    const auto uid = makeUID();
    const auto tmc = makeTMC();

    auto nextTMC = tmc;
    nextTMC[0]   = 0x02;

    const auto first = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, nextTMC, uid);

    EXPECT_NE(first.macKey, second.macKey);
    EXPECT_NE(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, UIDChangesDerivedKeys)
{
    const auto key = makeKey();
    const auto tmc = makeTMC();
    const auto uid = makeUID();

    auto anotherUID = uid;
    anotherUID.back() ^= 0x01;

    const auto first = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, anotherUID);

    EXPECT_NE(first.macKey, second.macKey);
    EXPECT_NE(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, RejectsInvalidKeyLength)
{
    const ByteVector invalidKey(15, 0x00);

    EXPECT_THROW(DESFireTransactionMACCrypto::deriveAESSessionKeys(invalidKey, makeTMC(), makeUID()),
                 LibLogicalAccessException);
}

TEST(DESFireTransactionMACCryptoTest, AcceptsValidUIDLengths)
{
    for (const std::size_t size : {4U, 7U, 10U})
    {
        EXPECT_NO_THROW(DESFireTransactionMACCrypto::deriveAESSessionKeys(makeKey(), makeTMC(), ByteVector(size, 0x00)))
            << "UID size : " << size;
    }
}

TEST(DESFireTransactionMACCryptoTest, RejectsInvalidUIDLengths)
{
    for (const std::size_t size : {0U, 1U, 5U, 6U, 8U, 9U, 11U, 12U})
    {
        EXPECT_THROW(DESFireTransactionMACCrypto::deriveAESSessionKeys(makeKey(), makeTMC(), ByteVector(size, 0x00)),
                     LibLogicalAccessException)
            << "UID size : " << size;
    }
}

TEST(DESFireTransactionMACCryptoTest, RejectsInvalidEncryptedReaderIDLength)
{
    const ByteVector invalidCiphertext(15, 0x00);

    EXPECT_THROW(DESFireTransactionMACCrypto::decryptPreviousReaderID(makeKey(), makeTMC(), makeUID(), invalidCiphertext),
                 LibLogicalAccessException);
}

TEST(DESFireTransactionMACCryptoTest, ReaderIDDecryptRoundTrip)
{
    const auto key = makeKey();
    const auto uid = makeUID();
    const auto tmc = makeTMC();

    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    const ByteVector encryptionKey(keys.encryptionKey.begin(), keys.encryptionKey.end());
    const ByteVector zeroIV(16, 0x00);
    const ByteVector plaintext = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7,
                                  0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF};
    const ByteVector ciphertext = AESHelper::AESEncrypt(plaintext, encryptionKey, zeroIV);

    ASSERT_EQ(ciphertext.size(), TransactionManagement::READER_ID_SIZE);

    const auto decrypted = DESFireTransactionMACCrypto::decryptPreviousReaderID(key, tmc, uid, ciphertext);

    EXPECT_EQ(ByteVector(decrypted.begin(), decrypted.end()), plaintext);
}

TEST(DESFireTransactionMACCryptoTest, VerifiesTMVAndRejectsTampering)
{
    const ByteVector key = makeKey();
    const ByteVector uid = makeUID();
    const auto tmc       = makeTMC();

    // This TMI must represent the exact protocol-defined input, including
    // the zero-padding added after each applicable transaction update
    const ByteVector tmi = {0x3D, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    const ByteVector macKey(keys.macKey.begin(), keys.macKey.end());
    const ByteVector zeroIV(16, 0x00);
    const ByteVector fullMAC = openssl::CMACCrypto::cmac(macKey, "aes", tmi, zeroIV);

    ASSERT_EQ(fullMAC.size(), 16U);

    TransactionManagement::TransactionMACValue tmv{};

    for (std::size_t i = 0; i < tmv.size(); ++i)
        tmv[i] = fullMAC[2U * i + 1U];

    EXPECT_TRUE(DESFireTransactionMACCrypto::verifyTMV(key, tmc, uid, tmi, tmv));

    tmv[0] ^= 0x01;

    EXPECT_FALSE(DESFireTransactionMACCrypto::verifyTMV(key, tmc, uid, tmi, tmv));
}

TEST(DESFireTransactionMACCryptoTest, AESCMACKnownAnswer)
{
    const ByteVector key = {0x2B, 0x7E, 0x15, 0x16, 0x28, 0xAE, 0xD2, 0xA6,
                            0xAB, 0xF7, 0x15, 0x88, 0x09, 0xCF, 0x4F, 0x3C};

    const ByteVector message = {0x6B, 0xC1, 0xBE, 0xE2, 0x2E, 0x40, 0x9F, 0x96,
                                0xE9, 0x3D, 0x7E, 0x11, 0x73, 0x93, 0x17, 0x2A};

    const ByteVector expected = {0x07, 0x0A, 0x16, 0xB4, 0x6B, 0x4D, 0x41, 0x44,
                                 0xF7, 0x9B, 0xDD, 0x9D, 0xD0, 0x4A, 0x28, 0x7C};

    const ByteVector zeroIV(16, 0x00);

    const ByteVector actual = openssl::CMACCrypto::cmac(key, "aes", message, zeroIV);

    EXPECT_EQ(actual, expected);
}

TEST(DESFireTransactionMACCryptoTest, SessionKeysMatchReferenceVector)
{
    const ByteVector key = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                            0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};

    const ByteVector uid = {0x04, 0x6F, 0x48, 0x8A, 0x1C, 0x1E, 0x90};

    const TransactionManagement::TransactionCounter tmc = {0x03, 0x00, 0x00, 0x00};

    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    // Populate only from an independently verified reference
    const ByteVector expectedMACKey = {0xCA, 0x1E, 0x03, 0x5A, 0xAC, 0xCD, 0xAB, 0x85,
                                       0xD5, 0xFE, 0xF3, 0xCE, 0x84, 0x00, 0x6C, 0xD6};
    const ByteVector expectedENCKey = {0x67, 0x3F, 0xAD, 0x03, 0x64, 0xBD, 0x36, 0x17,
                                       0x40, 0xFE, 0xCE, 0xB6, 0x2C, 0x01, 0x99, 0x21};

    EXPECT_EQ(keys.macKey, expectedMACKey);
    EXPECT_EQ(keys.encryptionKey, expectedENCKey);
}

TEST(DESFireTransactionMACCryptoTest, FullCMACAndTMVMatchReferenceVector)
{
    const ByteVector key = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                            0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};

    const ByteVector uid = {0x04, 0x6F, 0x48, 0x8A, 0x1C, 0x1E, 0x90};

    const TransactionManagement::TransactionCounter tmc = {0x04, 0x00, 0x00, 0x00};

    /// Deterministic 80 byte TMI from real hardware test.
    /// Provides regression coverage for Transaction MAC verification against actual DESFire protocol behavior.
    const ByteVector tmi = {0xC8, 0x28, 0xBF, 0x19, 0x82, 0xBE, 0x08, 0x6F, 0xBC, 0x60,
                            0xA2, 0x2D, 0xAE, 0xB6, 0x66, 0x13, 0xEE, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x3D, 0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00,
                            0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    ASSERT_EQ(tmi.size(), 80U);
    ASSERT_EQ(tmi.size() % 16, 0U);

    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    const ByteVector macKey(keys.macKey.begin(), keys.macKey.end());
    const ByteVector zeroIV(16, 0x00);
    const ByteVector fullMAC = openssl::CMACCrypto::cmac(macKey, "aes", tmi, zeroIV);

    ASSERT_EQ(fullMAC.size(), 16U);

    TransactionManagement::TransactionMACValue expectedTMV{};

    // Use the same truncation convention as verifyTMV()
    for (std::size_t i = 0; i < expectedTMV.size(); ++i)
        expectedTMV[i] = fullMAC[2U * i + 1U];

    EXPECT_TRUE(DESFireTransactionMACCrypto::verifyTMV(key, tmc, uid, tmi, expectedTMV));

    auto tamperedTMV = expectedTMV;
    tamperedTMV[0] ^= 0x01;

    EXPECT_FALSE(DESFireTransactionMACCrypto::verifyTMV(key, tmc, uid, tmi, tamperedTMV));
}

TEST(DESFireTransactionMACCryptoTest, CounterByteOrderAffectsDerivedKeys)
{
    auto tmc1 = TransactionManagement::TransactionCounter{0xFF, 0x00, 0x00, 0x00};
    auto tmc2 = TransactionManagement::TransactionCounter{0x00, 0x01, 0x00, 0x00};

    const auto first = DESFireTransactionMACCrypto::deriveAESSessionKeys(makeKey(), tmc1, makeUID());
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(makeKey(), tmc2, makeUID());

    EXPECT_NE(first.macKey, second.macKey);
    EXPECT_NE(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, AES256Derives32ByteSessionKeys)
{
    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(makeAES256Key(), makeTMC(), makeUID());

    ASSERT_EQ(keys.macKey.size(), 32U);
    ASSERT_EQ(keys.encryptionKey.size(), 32U);

    EXPECT_NE(keys.macKey, keys.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, AES256DerivationIsDeterministic)
{
    const auto key = makeAES256Key();
    const auto tmc = makeTMC();
    const auto uid = makeUID();

    const auto first = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    EXPECT_EQ(first.macKey, second.macKey);
    EXPECT_EQ(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, AES256CounterChangesDerivedKeys)
{
    const auto key = makeAES256Key();
    const auto uid = makeUID();
    const auto tmc = makeTMC();

    auto nextTMC = tmc;
    nextTMC[0] ^= 0x01;

    const auto first = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, nextTMC, uid);

    EXPECT_NE(first.macKey, second.macKey);
    EXPECT_NE(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, AES256UIDChangesDerivedKeys)
{
    const auto key = makeAES256Key();
    const auto tmc = makeTMC();
    const auto uid = makeUID();

    auto anotherUID = uid;
    anotherUID.back() ^= 0x01;

    const auto first = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);
    const auto second = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, anotherUID);

    EXPECT_NE(first.macKey, second.macKey);
    EXPECT_NE(first.encryptionKey, second.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, AES256ReaderIDDecryptRoundTrip)
{
    const auto key = makeAES256Key();
    const auto uid = makeUID();
    const auto tmc = makeTMC();

    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    ASSERT_EQ(keys.encryptionKey.size(), 32U);

    const ByteVector zeroIV(16, 0x00);

    const ByteVector plaintext = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7,
                                  0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF};

    const ByteVector ciphertext = AESHelper::AESEncrypt(plaintext, keys.encryptionKey, zeroIV);

    ASSERT_EQ(ciphertext.size(), TransactionManagement::READER_ID_SIZE);

    const auto decrypted = DESFireTransactionMACCrypto::decryptPreviousReaderID(key, tmc, uid, ciphertext);

    EXPECT_EQ(ByteVector(decrypted.begin(), decrypted.end()), plaintext);
}

TEST(DESFireTransactionMACCryptoTest, AES256VerifiesTMVAndRejectsTampering)
{
    const auto key = makeAES256Key();
    const auto uid = makeUID();
    const auto tmc = makeTMC();

    const ByteVector tmi = {0x3D, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

    ASSERT_EQ(keys.macKey.size(), 32U);

    const ByteVector zeroIV(16, 0x00);
    const ByteVector fullMAC = openssl::CMACCrypto::cmac(keys.macKey, "aes", tmi, zeroIV);

    ASSERT_EQ(fullMAC.size(), 16U);
    
    TransactionManagement::TransactionMACValue tmv{};

    for (std::size_t i = 0; i < tmv.size(); ++i)
        tmv[i] = fullMAC[2U * i + 1U];

    EXPECT_TRUE(DESFireTransactionMACCrypto::verifyTMV(key, tmc, uid, tmi, tmv));

    tmv[0] ^= 0x01;

    EXPECT_FALSE(DESFireTransactionMACCrypto::verifyTMV(key, tmc, uid, tmi, tmv));
}

TEST(DESFireTransactionMACCryptoTest, AES256CMACKnownAnswer)
{
    const ByteVector key = {0x60, 0x3D, 0xEB, 0x10, 0x15, 0xCA, 0x71, 0xBE,
                            0x2B, 0x73, 0xAE, 0xF0, 0x85, 0x7D, 0x77, 0x81,
                            0x1F, 0x35, 0x2C, 0x07, 0x3B, 0x61, 0x08, 0xD7,
                            0x2D, 0x98, 0x10, 0xA3, 0x09, 0x14, 0xDF, 0xF4};

    const ByteVector emptyMessage;
    const ByteVector zeroIV(16, 0x00);

    const ByteVector expected = {0x02, 0x89, 0x62, 0xF6, 0x1B, 0x7B, 0xF8, 0x9E,
                                 0xFC, 0x6B, 0x55, 0x1F, 0x46, 0x67, 0xD9, 0x83};

    const ByteVector actual = openssl::CMACCrypto::cmac(key, "aes", emptyMessage, zeroIV);

    EXPECT_EQ(actual, expected);
}

TEST(DESFireTransactionMACCryptoTest, RejectsAES192KeyLength)
{
    const ByteVector invalidKey(24, 0x00);

    EXPECT_THROW(DESFireTransactionMACCrypto::deriveAESSessionKeys(invalidKey, makeTMC(), makeUID()),
        LibLogicalAccessException);
}

TEST(DESFireTransactionMACCryptoTest, RejectsOversizedKeyLength)
{
    const ByteVector invalidKey(33, 0x00);

    EXPECT_THROW(DESFireTransactionMACCrypto::deriveAESSessionKeys(invalidKey, makeTMC(), makeUID()),
        LibLogicalAccessException);
}

TEST(DESFireTransactionMACCryptoTest, SupportsAllValidUIDLengthsAES128)
{
    const auto key = makeKey();
    const auto tmc = makeTMC();

    for (const std::size_t uidSize : {4U, 7U, 10U})
    {
        const auto uid = makeUID(uidSize);
        const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

        EXPECT_EQ(keys.macKey.size(), 16U) << "UID size : " << uidSize;
        EXPECT_EQ(keys.encryptionKey.size(), 16U) << "UID size : " << uidSize;

        EXPECT_NE(keys.macKey, keys.encryptionKey) << "UID size : " << uidSize;
    }
}

TEST(DESFireTransactionMACCryptoTest, SupportsAllValidUIDLengthsAES256)
{
    const auto key = makeAES256Key();
    const auto tmc = makeTMC();

    for (const std::size_t uidSize : {4U, 7U, 10U})
    {
        const auto uid = makeUID(uidSize);
        const auto keys = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid);

        EXPECT_EQ(keys.macKey.size(), 32U) << "UID size : " << uidSize;
        EXPECT_EQ(keys.encryptionKey.size(), 32U) << "UID size : " << uidSize;

        EXPECT_NE(keys.macKey, keys.encryptionKey) << "UID size : " << uidSize;
    }
}

TEST(DESFireTransactionMACCryptoTest, DifferentUIDLengthsProduceDifferentKeys)
{
    const auto key = makeKey();
    const auto tmc = makeTMC();

    const auto keys4 = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, makeUID(4));
    const auto keys7 = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, makeUID(7));
    const auto keys10 = DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, makeUID(10));

    EXPECT_NE(keys4.macKey, keys7.macKey);
    EXPECT_NE(keys4.macKey, keys10.macKey);
    EXPECT_NE(keys7.macKey, keys10.macKey);

    EXPECT_NE(keys4.encryptionKey, keys7.encryptionKey);
    EXPECT_NE(keys4.encryptionKey, keys10.encryptionKey);
    EXPECT_NE(keys7.encryptionKey, keys10.encryptionKey);
}

TEST(DESFireTransactionMACCryptoTest, RejectsUnsupportedUIDLengths)
{
    const auto key = makeKey();
    const auto tmc = makeTMC();

    for (const std::size_t uidSize : {0U, 1U, 5U, 6U, 8U, 9U, 11U, 12U})
    {
        const ByteVector uid(uidSize, 0x00);

        EXPECT_THROW(DESFireTransactionMACCrypto::deriveAESSessionKeys(key, tmc, uid), LibLogicalAccessException)
            << "UID size : " << uidSize;
    }
}

TEST(DESFireTransactionMACCryptoTest, VerifyTMVSupportsAllValidUIDLengths)
{
    const auto key = makeKey();
    const auto tmc = makeTMC();

    const ByteVector tmi(16, 0x00);
    const TransactionManagement::TransactionMACValue tmv{};

    for (const std::size_t uidSize : {4U, 7U, 10U})
    {
        EXPECT_NO_THROW(DESFireTransactionMACCrypto::verifyTMV(key, tmc, makeUID(uidSize), tmi, tmv))
            << "UID size : " << uidSize;
    }
}

TEST(DESFireTransactionMACCryptoTest, DecryptReaderIDSupportsAllValidUIDLengths)
{
    const auto key = makeKey();
    const auto tmc = makeTMC();

    const ByteVector ciphertext(16, 0x00);

    for (const std::size_t uidSize : {4U, 7U, 10U})
    {
        EXPECT_NO_THROW(DESFireTransactionMACCrypto::decryptPreviousReaderID(key, tmc, makeUID(uidSize), ciphertext))
            << "UID size : " << uidSize;
    }
}
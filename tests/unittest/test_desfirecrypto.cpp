#include <gtest/gtest.h>

#include "desfire_test_helpers.hpp"

#include <logicalaccess/plugins/cards/desfire/desfireev1chip.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/myexception.hpp>

using namespace logicalaccess;

namespace
{
class ExportingExternalStorage : public ExternalAESStorage
{
  public:
    explicit ExportingExternalStorage(ByteVector secret)
        : ExternalAESStorage(secret), secret_(std::move(secret)) {}
    ByteVector exportKeyData(std::shared_ptr<Key>) override { return secret_; }
  private:
    ByteVector secret_;
};

class ExportingDiversifyingStorage : public ExternalAESStorage
{
  public:
    explicit ExportingDiversifyingStorage(ByteVector derived)
        : ExternalAESStorage(ByteVector(derived.size(), 0)), derived_(std::move(derived)) {}
    void diversifyKey(std::shared_ptr<Key> key, const ByteVector &) override
    {
        key->setKeyStorage(std::make_shared<ExportingExternalStorage>(derived_));
    }
  private:
    ByteVector derived_;
};

class RecordingEV1ChangeKey : public DESFireEV1ISO7816Commands
{
  public:
    ByteVector command;
  protected:
    ISO7816Response transmit_plain(unsigned char instruction, const ByteVector &data,
                                   unsigned char, bool) override
    {
        EXPECT_EQ(DF_INS_CHANGE_KEY, instruction);
        command = data;
        return ISO7816Response({}, 0x91, 0x00);
    }
};
} // namespace

TEST(DESFireEV2AuthenticationTest, AESKeyMaterialUsesStorageDiversificationAndExport)
{
    const ByteVector input = {1, 2, 3, 4};
    const auto test = makeAuthenticationCase(1);
    DESFireCrypto crypto;
    ByteVector material;
    crypto.getKey(test.key, input, material);
    EXPECT_EQ(test.secret, material);

    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
    auto nonExportable = std::make_shared<ExternalDiversifyingStorage>(ByteVector(16, 0x55), makeKey(), input);
    key->setKeyStorage(nonExportable);
    EXPECT_THROW(crypto.getKey(key, input, material), LibLogicalAccessException);
    EXPECT_EQ(nonExportable, key->getKeyStorage());

    auto exportable = std::make_shared<ExportingDiversifyingStorage>(makeKey());
    key->setKeyStorage(exportable);
    crypto.getKey(key, input, material);
    EXPECT_EQ(makeKey(), material);
    EXPECT_EQ(exportable, key->getKeyStorage());
}

TEST(DESFireEV2AuthenticationTest, DESKeyMaterialUsesStorageDiversification)
{
    const ByteVector input = {1, 2, 3, 4};
    for (const auto type : {DF_KEY_DES, DF_KEY_3K3DES})
    {
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(type);
        key->setData(ByteVector(key->getLength(), 0x55));
        key->setKeyVersion(0x31);
        auto diversification = std::make_shared<NXPAV2KeyDiversification>(input);
        key->setKeyDiversification(diversification);
        ByteVector expected = diversification->getDiversifiedKey(key, input);
        for (unsigned int i = 0; i < 8; ++i)
            expected[7 - i] = static_cast<unsigned char>((expected[7 - i] & 0xfe) |
                                                         ((key->getKeyVersion() >> i) & 1));

        ByteVector actual;
        DESFireCrypto::getKey(key, input, actual);
        EXPECT_EQ(expected, actual);
        EXPECT_EQ(ByteVector(key->getLength(), 0x55), key->getData());
    }
}

TEST(DESFireEV2AuthenticationTest, KeyChangeUsesDiversifiedExportableKey)
{
    const ByteVector input = {1, 2, 3, 4};
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyVersion(0x31);
    key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
    key->setKeyStorage(std::make_shared<ExportingDiversifyingStorage>(makeKey()));
    auto rawKey = std::make_shared<DESFireKey>(makeKey());
    rawKey->setKeyType(DF_KEY_AES);
    rawKey->setKeyVersion(0x31);

    DUOXCrypto actualDuox;
    DUOXCrypto expectedDuox;
    actualDuox.d_currentKeyNo = expectedDuox.d_currentKeyNo = 1;
    EXPECT_EQ(expectedDuox.buildChangeKeyData(0, 1, {}, rawKey, {}),
              actualDuox.buildChangeKeyData(0, 1, {}, key, input));

    DESFireEV2Crypto actualEV2;
    DESFireEV2Crypto expectedEV2;
    for (auto *crypto : {&actualEV2, &expectedEV2})
    {
        crypto->initializeSecureMessagingState();
        crypto->setTI({1, 2, 3, 4});
        crypto->d_auth_method = CM_EV2;
        crypto->d_sessionKey = ByteVector(16, 0x24);
        crypto->d_macSessionKey = ByteVector(16, 0x42);
    }
    EXPECT_EQ(expectedEV2.changeKey_PICC(1, {}, rawKey, {}),
              actualEV2.changeKey_PICC(1, {}, key, input));

    key->setKeyStorage(std::make_shared<ExternalDiversifyingStorage>(
        ByteVector(16, 0x55), makeKey(), input));
    EXPECT_THROW(actualDuox.buildChangeKeyData(0, 1, {}, key, input), LibLogicalAccessException);
}

TEST(DESFireEV2AuthenticationTest, LegacyChangeKeyDiversifiesOpaqueOldAndNewKeys)
{
    const ByteVector oldInput = {1, 2, 3, 4};
    const ByteVector newInput = {5, 6, 7, 8};
    const ByteVector oldSecret = makeKey();
    const ByteVector newSecret(16, 0x53);
    auto method = std::make_shared<NXPAV2KeyDiversification>();
    auto makeKeyForStorage = [method](const ByteVector &secret, bool opaque) {
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyVersion(0x31);
        key->setKeyDiversification(method);
        if (opaque)
            key->setKeyStorage(std::make_shared<ExternalAESStorage>(secret));
        else
            key->setData(secret);
        return key;
    };
    auto oldKey = makeKeyForStorage(oldSecret, true);
    auto newKey = makeKeyForStorage(newSecret, true);
    auto oldReference = makeKeyForStorage(oldSecret, false);
    auto newReference = makeKeyForStorage(newSecret, false);
    DESFireCrypto actual, expected;
    actual.d_sessionKey = expected.d_sessionKey = ByteVector(16, 0x24);
    actual.setKey(0, 0, 1, oldKey);
    expected.setKey(0, 0, 1, oldReference);

    EXPECT_EQ(expected.changeKey_PICC(1, oldInput, newReference, newInput),
              actual.changeKey_PICC(1, oldInput, newKey, newInput));
    EXPECT_EQ(KST_READER_MEMORY, oldKey->getKeyStorage()->getType());
    EXPECT_EQ(KST_READER_MEMORY, newKey->getKeyStorage()->getType());
}

TEST(DESFireEV2AuthenticationTest, EV1ChangeKeyDiversifiesOpaqueOldAndNewKeys)
{
    const ByteVector oldInput = {1, 2, 3, 4};
    const ByteVector newInput = {5, 6, 7, 8};
    auto makeKeyForStorage = [](const ByteVector &secret, const ByteVector &input, bool opaque) {
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyVersion(0x31);
        key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
        if (opaque)
            key->setKeyStorage(std::make_shared<ExternalAESStorage>(secret));
        else
            key->setData(secret);
        return key;
    };
    auto oldKey = makeKeyForStorage(makeKey(), oldInput, true);
    auto newKey = makeKeyForStorage(ByteVector(16, 0x53), newInput, true);
    auto oldReference = makeKeyForStorage(makeKey(), oldInput, false);
    auto newReference = makeKeyForStorage(ByteVector(16, 0x53), newInput, false);
    auto actualChip = std::make_shared<DESFireEV1Chip>();
    auto expectedChip = std::make_shared<DESFireEV1Chip>();
    RecordingEV1ChangeKey actual, expected;
    actual.setChip(actualChip);
    expected.setChip(expectedChip);
    actualChip->getCrypto()->d_sessionKey = expectedChip->getCrypto()->d_sessionKey =
        ByteVector(16, 0x24);
    actualChip->getCrypto()->setKey(0, 0, 1, oldKey);
    expectedChip->getCrypto()->setKey(0, 0, 1, oldReference);

    actual.changeKey(1, newKey);
    expected.changeKey(1, newReference);
    ASSERT_FALSE(actual.command.empty());
    EXPECT_EQ(expected.command, actual.command);
    EXPECT_EQ(oldKey->getKeyStorage()->getType(), KST_READER_MEMORY);
    EXPECT_EQ(newKey->getKeyStorage()->getType(), KST_READER_MEMORY);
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

    key->setLength(20);
    key->setData(ByteVector(20, 0));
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


TEST(DESFireCryptoTest, RejectsShortAnswers)
{
    // What the card sends must never be read past its end.
    DESFireCrypto crypto;
    const ByteVector key(16, 0x01);
    EXPECT_THROW(DESFireCrypto::desfire_decrypt(key, {}, 0), LibLogicalAccessException);
    EXPECT_THROW(DESFireCrypto::desfire_decrypt(key, {1, 2, 3}, 0), LibLogicalAccessException);
    EXPECT_THROW(DESFireCrypto::desfire_decrypt(key, ByteVector(8, 0x42), 0),
                 LibLogicalAccessException);

    for (const size_t size : {0, 1, 7})
    {
        const ByteVector answer(size, 0x00);
        EXPECT_THROW(crypto.authenticate_PICC1(0, {}, answer), LibLogicalAccessException);
        EXPECT_THROW(crypto.aes_authenticate_PICC1(0, {}, answer), LibLogicalAccessException);
        EXPECT_THROW(crypto.iso_authenticate_PICC1(0, {}, answer, 8), LibLogicalAccessException);
    }
}

TEST(DESFireCryptoTest, RejectsAMACWithoutData)
{
    DESFireCrypto crypto;
    crypto.d_auth_method = CM_LEGACY;
    crypto.d_mac_size    = 4;
    crypto.d_sessionKey  = ByteVector(16, 0x01);
    crypto.initBuf();
    EXPECT_THROW(crypto.verifyMAC(true, {1, 2, 3, 4}), LibLogicalAccessException);
}

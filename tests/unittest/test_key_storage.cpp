#include <gtest/gtest.h>
#include <logicalaccess/utils.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/cards/readermemorykeystorage.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/services/ecdsa_crypto_service.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <boost/property_tree/ptree.hpp>
#include <cstdlib>

using namespace logicalaccess;

namespace
{
class RecordingStorage : public KeyStorage
{
  public:
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "RecordingStorage"; }
    bool supportsAES() const override { return true; }

    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override
    {
        lastIv = iv;
        lastKey = key;
        return data;
    }

    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override
    {
        lastIv = iv;
        lastKey = key;
        return data;
    }

    ByteVector lastIv;
    std::weak_ptr<Key> lastKey;
};

class HiddenAESStorage : public KeyStorage
{
  public:
    explicit HiddenAESStorage(ByteVector secret) : secret_(std::move(secret)) {}
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "HiddenAESStorage"; }
    bool supportsAES() const override { return true; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key>) override
    {
        ++encryptions;
        return AESHelper::AESEncrypt(data, secret_, iv);
    }

    int encryptions = 0;
  private:
    ByteVector secret_;
};

class NativeCMACStorage : public HiddenAESStorage
{
  public:
    using HiddenAESStorage::HiddenAESStorage;
    ByteVector aesCmac(const ByteVector &, std::shared_ptr<Key>) override
    {
        return ByteVector(16, 0x42);
    }
};

class InvalidCMACStorage : public HiddenAESStorage
{
  public:
    using HiddenAESStorage::HiddenAESStorage;
    ByteVector aesCmac(const ByteVector &, std::shared_ptr<Key>) override
    {
        return {};
    }
};

class VariableLengthKey : public Key
{
  public:
    size_t getLength() const override { return 0; }
    std::string getDefaultXmlNodeName() const override { return "VariableLengthKey"; }
};

class TestDiversification : public KeyDiversification
{
  public:
    explicit TestDiversification(ByteVector result) : result_(std::move(result)) {}
    void initDiversification(ByteVector, unsigned int, std::shared_ptr<Key>,
                             unsigned char, ByteVector &) override {}
    ByteVector getDiversifiedKey(std::shared_ptr<Key>, ByteVector) override { return result_; }
    std::string getKeyDiversificationType() override { return "Test"; }
    void serialize(boost::property_tree::ptree &) override {}
    void unSerialize(boost::property_tree::ptree &) override {}
    std::string getDefaultXmlNodeName() const override { return "TestDiversification"; }
  private:
    ByteVector result_;
};
}

TEST(test_key_storage, memory_diversification_handles_variable_length_keys)
{
    auto key = std::make_shared<VariableLengthKey>();
    key->setData(ByteVector(16, 0x11));
    const ByteVector derived(32, 0x42);
    key->setKeyDiversification(std::make_shared<TestDiversification>(derived));
    key->getKeyStorage()->diversifyKey(key, {1});
    EXPECT_EQ(derived, key->getData());

    key->setKeyDiversification(std::make_shared<TestDiversification>(ByteVector{}));
    EXPECT_THROW(key->getKeyStorage()->diversifyKey(key, {1}), LibLogicalAccessException);
    EXPECT_EQ(derived, key->getData());
}

TEST(test_key_storage, opaque_storage_rejects_legacy_diversification)
{
    auto storage = std::make_shared<RecordingStorage>();
    auto key = std::make_shared<VariableLengthKey>();
    key->setKeyStorage(storage);
    key->setKeyDiversification(std::make_shared<TestDiversification>(ByteVector(16, 0x42)));
    EXPECT_THROW(storage->diversifyKey(key, {1}), LibLogicalAccessException);
    EXPECT_EQ(storage, key->getKeyStorage());
}

TEST(test_key_storage, sam_offline_crypto_configuration_roundtrips_and_defaults)
{
    SAMKeyStorage storage;
    EXPECT_FALSE(storage.getUseOfflineCrypto());
    storage.setKeySlot(0x17);
    storage.setUseOfflineCrypto(true);
    boost::property_tree::ptree tree;
    storage.serialize(tree);
    SAMKeyStorage restored;
    restored.unSerialize(tree.get_child("SAMKeyStorage"));
    EXPECT_TRUE(restored.getUseOfflineCrypto());
    EXPECT_EQ(0x17, restored.getKeySlot());

    tree.get_child("SAMKeyStorage").erase("UseOfflineCrypto");
    restored.unSerialize(tree.get_child("SAMKeyStorage"));
    EXPECT_FALSE(restored.getUseOfflineCrypto());
}

TEST(test_key_storage, serialization_omits_data_for_external_storage)
{
    const KeyStorageType types[] = {KST_READER_MEMORY, KST_SAM, KST_PKCS, KST_TPM,
                                    KST_CALYPSO_SAM};
    for (auto type : types)
    {
        SCOPED_TRACE(static_cast<int>(type));
        for (bool ciphered : {false, true})
        {
            AES128Key key;
            key.setData(ByteVector(16, 0x42));
            key.setStoreCipheredData(ciphered);
            key.setKeyStorage(KeyStorage::getKeyStorageFromType(type));
            boost::property_tree::ptree tree;
            key.serialize(tree);
            auto &node = tree.get_child("AES128Key");
            EXPECT_FALSE(node.get<bool>("IsCiphered"));
            EXPECT_TRUE(node.get<std::string>("Data").empty());

            AES128Key restored;
            restored.unSerialize(node);
            ASSERT_TRUE(restored.getKeyStorage());
            EXPECT_EQ(type, restored.getKeyStorage()->getType());
            EXPECT_EQ(ByteVector(16, 0), restored.getData());
        }
    }
}

TEST(test_key_storage, serialization_preserves_computer_memory_data)
{
    const ByteVector data(16, 0x42);
    for (bool ciphered : {false, true})
    {
        AES128Key key(data);
        key.setStoreCipheredData(ciphered);
        boost::property_tree::ptree tree;
        key.serialize(tree);
        auto &node = tree.get_child("AES128Key");
        EXPECT_EQ(ciphered, node.get<bool>("IsCiphered"));
        EXPECT_FALSE(node.get<std::string>("Data").empty());

        AES128Key restored;
        restored.unSerialize(node);
        EXPECT_EQ(data, restored.getData());
    }
}

TEST(test_key_storage, deserialization_accepts_legacy_external_key_data)
{
    AES128Key key;
    key.setKeyStorage(std::make_shared<ReaderMemoryKeyStorage>());
    boost::property_tree::ptree tree;
    key.serialize(tree);
    auto &node = tree.get_child("AES128Key");
    node.put("Data", AES128Key(ByteVector(16, 0x42)).getString());

    AES128Key restored;
    restored.unSerialize(node);
    EXPECT_EQ(ByteVector(16, 0x42), restored.getData());
    EXPECT_EQ(KST_READER_MEMORY, restored.getKeyStorage()->getType());
}

TEST(test_key_storage, tpm_reference_roundtrips_without_authorization)
{
    auto storage = std::make_shared<TPMKeyStorage>();
    storage->setHandle(0x81010002);
    storage->setObjectName({0x00, 0x0b, 0x12, 0x34});
    storage->setAuthorization({0xde, 0xad, 0xbe, 0xef});
    auto key = std::make_shared<AES128Key>();
    key->setData(ByteVector(16, 0x42));
    key->setKeyStorage(storage);

    boost::property_tree::ptree tree;
    key->serialize(tree);
    auto &keyNode = tree.get_child("AES128Key");
    EXPECT_FALSE(keyNode.get<bool>("IsCiphered"));
    EXPECT_TRUE(keyNode.get<std::string>("Data").empty());
    const auto &node = keyNode.get_child("TPMKeyStorage");
    EXPECT_EQ(2U, node.size());
    EXPECT_FALSE(node.get_child_optional("Authorization"));
    AES128Key restored;
    restored.unSerialize(keyNode);
    auto restoredStorage = std::dynamic_pointer_cast<TPMKeyStorage>(restored.getKeyStorage());
    ASSERT_TRUE(restoredStorage);
    EXPECT_EQ(0x81010002U, restoredStorage->getHandle());
    EXPECT_EQ(storage->getObjectName(), restoredStorage->getObjectName());
}

TEST(test_key_storage, tpm_reference_accepts_individual_identifiers)
{
    for (bool byHandle : {false, true})
    {
        TPMKeyStorage storage;
        if (byHandle)
            storage.setHandle(0x81010002);
        else
            storage.setObjectName({0x00, 0x0b, 0x12, 0x34});
        boost::property_tree::ptree tree;
        storage.serialize(tree);
        auto &node = tree.get_child("TPMKeyStorage");
        EXPECT_FALSE(node.get_child_optional(byHandle ? "ObjectName" : "Handle"));

        TPMKeyStorage restored;
        restored.setHandle(0x81010003);
        restored.setObjectName({0x01});
        restored.unSerialize(node);
        EXPECT_EQ(storage.getHandle(), restored.getHandle());
        EXPECT_EQ(storage.getObjectName(), restored.getObjectName());

        boost::property_tree::ptree roundtrip;
        restored.serialize(roundtrip);
        const auto &result = roundtrip.get_child("TPMKeyStorage");
        if (byHandle)
            EXPECT_EQ(storage.getHandle(), result.get<uint32_t>("Handle"));
        else
            EXPECT_EQ(BufferHelper::getHex(storage.getObjectName()),
                      result.get<std::string>("ObjectName"));
        EXPECT_FALSE(result.get_child_optional(byHandle ? "ObjectName" : "Handle"));
    }

    boost::property_tree::ptree invalid;
    invalid.put("Handle", "not-a-handle");
    TPMKeyStorage storage;
    EXPECT_THROW(storage.unSerialize(invalid), boost::property_tree::ptree_bad_data);
}

// RFC 6979, A.2.5: P-256, SHA-256 and the "sample" message.
TEST(test_key_storage, ecdsa_known_vector)
{
    const auto privateKey = BufferHelper::fromHexString(
        "C9AFA9D845BA75166B5C215767B1D6934E50C3DB36E89B127B8A622B120F6721");
    const auto publicKey = BufferHelper::fromHexString(
        "0460FED4BA255A9D31C961EB74C6356D68C049B8923B61FA6CE669622E60F29FB6"
        "7903FE1008B8BC99A41AE9E95628BC64F2F1B20C2D7E9F5177A3C294D4462299");
    auto signature = BufferHelper::fromHexString(
        "EFD48B2AACB6A8FD1140DD9CD45E81D69D2C877B56AAF991C34D0EA84EAF3716"
        "F7CB1C942D657C41D436C7A1B6E29F65F3E900DBB9AFF4064DC4AB2F843ACDA8");
    const ByteVector message = {'s', 'a', 'm', 'p', 'l', 'e'};
    const auto digest        = openssl::SHA256Hash(message);
    EXPECT_TRUE(p256::verify(publicKey, digest, signature));
    ++signature.back();
    EXPECT_FALSE(p256::verify(publicKey, digest, signature));
    EXPECT_FALSE(p256::verify(publicKey, digest, ByteVector(64)));
    EXPECT_FALSE(p256::verify(publicKey, digest, ByteVector(64, 0xFF)));
    EXPECT_FALSE(p256::verify(publicKey, digest, {}));

    ECDSACryptoService service;
    const auto key = std::make_shared<P256Key>(privateKey);
    EXPECT_TRUE(key->getKeyStorage()->supportsECDSA());
    EXPECT_EQ(publicKey, service.getPublicKey(key));
    EXPECT_TRUE(p256::verify(publicKey, digest, service.sign(message, key)));
    EXPECT_THROW(key->getKeyStorage()->ecdsaSign(message, key), LibLogicalAccessException);

    // A public key of another key, then not on the curve
    key->setPublicKey(p256::getPublicKey(ByteVector(32, 0x01)));
    EXPECT_THROW(service.sign(message, key), LibLogicalAccessException);
    auto invalid = publicKey;
    ++invalid.back();
    key->setPublicKey(invalid);
    EXPECT_THROW(service.getPublicKey(key), LibLogicalAccessException);
}

TEST(test_key_storage, ecdsa_refuses_invalid_keys)
{
    ECDSACryptoService service;
    EXPECT_THROW(service.sign({}, nullptr), LibLogicalAccessException);
    EXPECT_THROW(service.sign({}, std::make_shared<P256Key>()), LibLogicalAccessException);
    for (const auto &value : {ByteVector(32, 0x00), ByteVector(32, 0xFF), ByteVector(31, 0x01)})
        EXPECT_THROW(p256::getPublicKey(value), LibLogicalAccessException);

    const auto key = std::make_shared<P256Key>(ByteVector(32, 0x01));
    key->setKeyStorage(std::make_shared<SAMKeyStorage>());
    EXPECT_FALSE(key->getKeyStorage()->supportsECDSA());
    EXPECT_THROW(service.sign({}, key), LibLogicalAccessException);
}

TEST(test_key_storage, p256_key_serialization)
{
    P256Key key(ByteVector(32, 0x42));
    key.setPublicKey(p256::getPublicKey(key.getData()));
    boost::property_tree::ptree tree;
    key.serialize(tree);
    P256Key loaded;
    loaded.unSerialize(tree.get_child("P256Key"));
    EXPECT_EQ(key.getData(), loaded.getData());
    EXPECT_EQ(key.getPublicKey(), loaded.getPublicKey());

    // The value of a key that is elsewhere isn't saved, but its public key is.
    key.setKeyStorage(std::make_shared<TPMKeyStorage>());
    tree.clear();
    key.serialize(tree);
    EXPECT_EQ("", tree.get<std::string>("P256Key.Data"));
    loaded.unSerialize(tree.get_child("P256Key"));
    EXPECT_EQ(key.getPublicKey(), loaded.getPublicKey());
}

TEST(test_key_storage, tpm_rejects_invalid_or_unavailable_operations)
{
    auto storage = std::make_shared<TPMKeyStorage>();
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);
    EXPECT_THROW(storage->aesEncrypt(ByteVector(15), ByteVector(16), key),
                 LibLogicalAccessException);
    EXPECT_THROW(storage->aesEncrypt(ByteVector(16), ByteVector(15), key),
                 LibLogicalAccessException);
    EXPECT_THROW(storage->aesEncrypt(ByteVector(16), ByteVector(16), key),
                 LibLogicalAccessException);
    EXPECT_THROW(storage->exportKeyData(key), LibLogicalAccessException);
    EXPECT_THROW(storage->ecdsaSign(ByteVector(32), key), LibLogicalAccessException);
    EXPECT_THROW(storage->getECPublicKey(key), LibLogicalAccessException);

    storage->setHandle(0x81010002);
    storage->setObjectName({0x00, 0x0b, 0x12, 0x34});
    EXPECT_THROW(storage->aesEncrypt(ByteVector(16), ByteVector(16), key),
                 LibLogicalAccessException);
    if (storage->supportsAES())
    {
        storage->setAuthorization({0x42});
        EXPECT_TRUE(storage->aesEncrypt({}, ByteVector(16), key).empty());
        storage->setObjectName({});
        EXPECT_TRUE(storage->aesEncrypt({}, ByteVector(16), key).empty());
        storage->setHandle(0);
        EXPECT_THROW(storage->aesEncrypt({}, ByteVector(16), key), LibLogicalAccessException);
        storage->setObjectName({0x00, 0x0b, 0x12, 0x34});
        EXPECT_TRUE(storage->aesEncrypt({}, ByteVector(16), key).empty());
        storage->setHandle(0x80000000);
        EXPECT_THROW(storage->aesEncrypt({}, ByteVector(16), key), LibLogicalAccessException);
        auto otherKey = std::make_shared<AES128Key>();
        EXPECT_THROW(storage->aesEncrypt(ByteVector(16), ByteVector(16), otherKey),
                     LibLogicalAccessException);
    }
}

TEST(test_key_storage, tpm_aes_cbc_known_vector_when_configured)
{
    auto storage = std::make_shared<TPMKeyStorage>();
    if (!storage->supportsAES())
        GTEST_SKIP() << "TPM support is disabled.";
    const char *handle = std::getenv("LLA_TPM_TEST_HANDLE");
    const char *name = std::getenv("LLA_TPM_TEST_NAME");
    const char *authorization = std::getenv("LLA_TPM_TEST_AUTH");
    if (!handle && !name && !authorization)
        GTEST_SKIP() << "No test TPM key configured.";
    ASSERT_TRUE(handle && name && authorization);
    char *end = nullptr;
    const auto value = std::strtoul(handle, &end, 0);
    ASSERT_TRUE(end && *end == '\0' && value >= 0x81000000UL && value <= 0x81ffffffUL);
    storage->setHandle(static_cast<uint32_t>(value));
    storage->setObjectName(BufferHelper::fromHexString(name));
    auto auth = BufferHelper::fromHexString(authorization);
    storage->setAuthorization(auth);
    security::secureZeroBuffer(auth);

    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);
    const auto iv = BufferHelper::fromHexString("000102030405060708090A0B0C0D0E0F");
    const auto plain = BufferHelper::fromHexString(
        "6BC1BEE22E409F96E93D7E117393172AAE2D8A571E03AC9C9EB76FAC45AF8E51");
    const auto cipher = BufferHelper::fromHexString(
        "7649ABAC8119B246CEE98E9B12E9197D5086CB9B507219EE95DB113A917678B2");
    AESCryptoService service;
    EXPECT_EQ(cipher, service.aes_encrypt(plain, iv, key));
    EXPECT_EQ(plain, service.aes_decrypt(cipher, iv, key));

    const auto expectedName = storage->getObjectName();
    storage->setObjectName({});
    EXPECT_EQ(cipher, service.aes_encrypt(plain, iv, key));
    EXPECT_EQ(plain, service.aes_decrypt(cipher, iv, key));
    storage->setHandle(0);
    storage->setObjectName(expectedName);
    EXPECT_EQ(cipher, service.aes_encrypt(plain, iv, key));
    EXPECT_EQ(plain, service.aes_decrypt(cipher, iv, key));

    auto wrongName = expectedName;
    ASSERT_FALSE(wrongName.empty());
    wrongName.back() ^= 1;
    storage->setObjectName(wrongName);
    EXPECT_THROW(service.aes_encrypt(plain, iv, key), LibLogicalAccessException);
    storage->setHandle(static_cast<uint32_t>(value));
    EXPECT_THROW(service.aes_encrypt(plain, iv, key), LibLogicalAccessException);
}

TEST(test_key_storage, tpm_name_only_rejects_duplicate_handles_when_configured)
{
    auto storage = std::make_shared<TPMKeyStorage>();
    if (!storage->supportsAES())
        GTEST_SKIP() << "TPM support is disabled.";
    const char *name = std::getenv("LLA_TPM_TEST_DUPLICATE_NAME");
    if (!name)
        GTEST_SKIP() << "No duplicate test TPM key configured.";
    const char *authorization = std::getenv("LLA_TPM_TEST_AUTH");
    ASSERT_TRUE(authorization);
    storage->setObjectName(BufferHelper::fromHexString(name));
    auto auth = BufferHelper::fromHexString(authorization);
    storage->setAuthorization(auth);
    security::secureZeroBuffer(auth);
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);

    try
    {
        storage->aesEncrypt(ByteVector(16), ByteVector(16), key);
        FAIL() << "Expected an ambiguous TPM key name error.";
    }
    catch (const LibLogicalAccessException &error)
    {
        EXPECT_NE(std::string(error.what()).find("Multiple persistent TPM keys"),
                  std::string::npos);
    }
}

TEST(test_key_storage, aes_cmac_with_non_exportable_key)
{
    const ByteVector secret = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
                               0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const ByteVector message = {
        0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
        0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c, 0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51,
        0x30, 0xc8, 0x1c, 0x46, 0xa3, 0x5c, 0xe4, 0x11};
    const ByteVector emptyMac = {0xbb, 0x1d, 0x69, 0x29, 0xe9, 0x59, 0x37, 0x28,
                                 0x7f, 0xa3, 0x7d, 0x12, 0x9b, 0x75, 0x67, 0x46};
    const ByteVector blockMac = {0x07, 0x0a, 0x16, 0xb4, 0x6b, 0x4d, 0x41, 0x44,
                                 0xf7, 0x9b, 0xdd, 0x9d, 0xd0, 0x4a, 0x28, 0x7c};
    const ByteVector partialMac = {0xdf, 0xa6, 0x67, 0x47, 0xde, 0x9a, 0xe6, 0x30,
                                   0x30, 0xca, 0x32, 0x61, 0x14, 0x97, 0xc8, 0x27};
    auto storage = std::make_shared<HiddenAESStorage>(secret);
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);
    AESCryptoService service;

    EXPECT_EQ(emptyMac, service.aes_cmac({}, key));
    EXPECT_EQ(blockMac, service.aes_cmac(ByteVector(message.begin(), message.begin() + 16), key));
    EXPECT_EQ(partialMac, service.aes_cmac(message, key));
    EXPECT_EQ(6, storage->encryptions);
}

TEST(test_key_storage, aes_cmac_can_use_native_storage_operation)
{
    auto storage = std::make_shared<NativeCMACStorage>(ByteVector(16, 0));
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);
    EXPECT_EQ(ByteVector(16, 0x42), AESCryptoService().aes_cmac({}, key));
    EXPECT_EQ(0, storage->encryptions);
}

TEST(test_key_storage, aes_cmac_rejects_bad_encryption_output)
{
    EXPECT_THROW(openssl::CMACCrypto::aesCmac({}, [](const ByteVector &, const ByteVector &) {
        return ByteVector();
    }), LibLogicalAccessException);

    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(std::make_shared<InvalidCMACStorage>(ByteVector(16, 0)));
    EXPECT_THROW(AESCryptoService().aes_cmac({}, key), LibLogicalAccessException);
}

TEST(test_key_storage, aes_dispatches_to_storage)
{
    auto storage = std::make_shared<RecordingStorage>();
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);
    AESCryptoService service;
    ByteVector data(16, 0x42), iv(16, 0x17);

    EXPECT_EQ(data, service.aes_encrypt(data, {}, key));
    EXPECT_EQ(ByteVector(16, 0), storage->lastIv);
    EXPECT_EQ(key, storage->lastKey.lock());
    EXPECT_EQ(data, service.aes_decrypt(data, iv, key));
    EXPECT_EQ(iv, storage->lastIv);
}

TEST(test_key_storage, aes_memory_known_vector)
{
    const ByteVector keyData = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
                                0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
    const ByteVector iv = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
                           0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
    const ByteVector plain = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
                              0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a};
    const ByteVector cipher = {0x76, 0x49, 0xab, 0xac, 0x81, 0x19, 0xb2, 0x46,
                               0xce, 0xe9, 0x8e, 0x9b, 0x12, 0xe9, 0x19, 0x7d};
    auto key = std::make_shared<AES128Key>(keyData);
    AESCryptoService service;
    EXPECT_EQ(cipher, service.aes_encrypt(plain, iv, key));
    EXPECT_EQ(plain, service.aes_decrypt(cipher, iv, key));
}

TEST(test_key_storage, aes_rejects_missing_or_unsupported_storage)
{
    AESCryptoService service;
    EXPECT_THROW(service.aes_encrypt({}, {}, nullptr), LibLogicalAccessException);
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(std::make_shared<ReaderMemoryKeyStorage>());
    EXPECT_THROW(service.aes_decrypt({}, {}, key), LibLogicalAccessException);
}

TEST(test_key_storage, clearing_or_destroying_a_key_preserves_independent_copies)
{
    const ByteVector secret(16, 0x42);
    auto key = std::make_shared<AES128Key>(secret);
    auto alias = key;
    AES128Key copy(*key);

    key.reset();
    EXPECT_EQ(secret, alias->getData());

    copy.clear();
    EXPECT_TRUE(copy.isEmpty());
    EXPECT_EQ(secret, alias->getData());

    const ByteVector replacement(16, 0x17);
    copy.setData(replacement);
    EXPECT_EQ(secret, alias->getData());
    *alias = *alias;
    EXPECT_EQ(secret, alias->getData());
    alias.reset();
    EXPECT_EQ(replacement, copy.getData());
}

TEST(test_key_storage, test_serialize)
{
    ComputerMemoryKeyStorage s;

    s.addMetadata("Lama", "Sticot");
    s.addMetadata("Lama2", "Sticot2");
    s.addMetadata("Lama3", "Sticot3");

    ASSERT_TRUE(s.hasMetadata("Lama"));
    ASSERT_TRUE(s.hasMetadata("Lama3"));
    ASSERT_TRUE(s.hasMetadata("Lama2"));

    ASSERT_EQ("Sticot", s.getMetadata("Lama"));
    ASSERT_EQ("Sticot2", s.getMetadata("Lama2"));
    ASSERT_EQ("Sticot3", s.getMetadata("Lama3"));

    std::cout << s.serialize() << std::endl;
}

TEST(test_key_storage, test_unserialize)
{
    ComputerMemoryKeyStorage s;
    std::string data = "<ComputerMemoryKeyStorage><KeyStorage><metadata><Lama>Sticot</"
                       "Lama><Lama2>Sticot2</Lama2><Lama3>Sticot3</Lama3></metadata></"
                       "KeyStorage></ComputerMemoryKeyStorage>";

    s.unSerialize(data, "");

    ASSERT_TRUE(s.hasMetadata("Lama"));
    ASSERT_TRUE(s.hasMetadata("Lama3"));
    ASSERT_TRUE(s.hasMetadata("Lama2"));
    ASSERT_EQ("Sticot", s.getMetadata("Lama"));
    ASSERT_EQ("Sticot2", s.getMetadata("Lama2"));
    ASSERT_EQ("Sticot3", s.getMetadata("Lama3"));
}

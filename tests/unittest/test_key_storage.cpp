#include <gtest/gtest.h>
#include <logicalaccess/utils.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/cards/readermemorykeystorage.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <boost/property_tree/ptree.hpp>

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

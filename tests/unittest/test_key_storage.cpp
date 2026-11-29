#include <gtest/gtest.h>
#include <logicalaccess/utils.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/cards/readermemorykeystorage.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>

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

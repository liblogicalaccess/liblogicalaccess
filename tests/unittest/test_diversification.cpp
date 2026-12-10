#include <gtest/gtest.h>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav1keydiversification.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/myexception.hpp>
#include "logicalaccess/bufferhelper.hpp"
#include "logicalaccess/plugins/crypto/signature_helper.hpp"
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

using namespace logicalaccess;

namespace
{
class OpaqueAESStorage : public KeyStorage
{
  public:
    explicit OpaqueAESStorage(ByteVector secret) : secret_(std::move(secret)) {}
    KeyStorageType getType() const override { return KST_PKCS; }
    std::string getDefaultXmlNodeName() const override { return "OpaqueAESStorage"; }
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
}

TEST(test_diversificaiton, av2)
{
    auto k = std::make_shared<DESFireKey>();
    k->setKeyType(DESFireKeyType::DF_KEY_AES);
    k->fromString("00 11 22 33 44 55 66 77 88 99 AA BB CC DD EE FF");

    auto div = std::make_shared<NXPAV2KeyDiversification>();
    k->setKeyDiversification(div);
    auto user_div_input =
        BufferHelper::fromHexString("04782E21801D803042F54E585020416275");

    auto diversified = div->getDiversifiedKey(k, user_div_input);

    ASSERT_EQ(BufferHelper::fromHexString("A8DD63A3B89D54B37CA802473FDA9175"),
              diversified);
}

namespace
{
// NEDAP Mobile Access computes AN10922 AES-128 diversification as CMAC(K, 0x01 || M) with standard CMAC padding,
// which only matches AN10922 when 0x01 || M is longer than one AES block.
ByteVector nedapDiversification(const ByteVector &key, const ByteVector &input)
{
    ByteVector message(1, NedapConstants::Crypto::DIVERSIFICATION_CONSTANT);
    message.insert(message.end(), input.begin(), input.end());

    return openssl::CMACCrypto::cmac(key, "aes", message, ByteVector(), NedapConstants::Crypto::AES_CMAC_SIZE);
}

void expectNedapMatchesAV2(const std::string &input)
{
    auto k = std::make_shared<DESFireKey>();
    k->setKeyType(DESFireKeyType::DF_KEY_AES);
    k->fromString("00 11 22 33 44 55 66 77 88 99 AA BB CC DD EE FF");

    const ByteVector divInput = BufferHelper::fromHexString(input);

    EXPECT_EQ(std::make_shared<NXPAV2KeyDiversification>()->getDiversifiedKey(k, divInput),
              nedapDiversification(BufferHelper::fromHexString("00112233445566778899AABBCCDDEEFF"), divInput));
}
} // namespace

TEST(test_diversificaiton, av2_matches_nedap_google_diversification)
{
    // Google input : VCUID (7) || AID (3) || FCI Info (1) || expiration timestamp (5)
    expectNedapMatchesAV2("04112233445566" "F056C1" "14" "0080000000");
}

TEST(test_diversificaiton, av2_matches_nedap_apple_diversification)
{
    // Apple input : UID (7) || AID (3) || random data from F056C0 (16)
    expectNedapMatchesAV2("04112233445566" "F056C1" "000102030405060708090A0B0C0D0E0F");
}

TEST(test_diversificaiton, av2_2)
{
    auto k = std::make_shared<DESFireKey>();
    k->setKeyType(DESFireKeyType::DF_KEY_AES);
    k->fromString("f3 f9 37 76 98 70 7b 68 8e af 84 ab e3 9e 37 91");

    auto div = std::make_shared<NXPAV2KeyDiversification>();
    k->setKeyDiversification(div);
    auto user_div_input = BufferHelper::fromHexString("04deadbeeffeed");

    auto diversified = div->getDiversifiedKey(k, user_div_input);

    ASSERT_EQ(BufferHelper::fromHexString("0bb408baff98b6ee9f2e1585777f6a51"),
              diversified);
}

TEST(test_diversificaiton, opaque_aes_uses_storage_and_materializes_derived_key)
{
    const ByteVector secret = BufferHelper::fromHexString("00112233445566778899AABBCCDDEEFF");
    const ByteVector input = BufferHelper::fromHexString("04782E21801D803042F54E585020416275");
    const ByteVector expected = BufferHelper::fromHexString("A8DD63A3B89D54B37CA802473FDA9175");
    auto storage = std::make_shared<OpaqueAESStorage>(secret);
    auto original = std::make_shared<DESFireKey>();
    original->setKeyType(DF_KEY_AES);
    original->setKeyStorage(storage);
    original->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>());
    auto copy = std::make_shared<DESFireKey>(*original);

    storage->diversifyKey(copy, input);
    EXPECT_EQ(expected, copy->getKeyStorage()->exportKeyData(copy));
    EXPECT_TRUE(std::dynamic_pointer_cast<ComputerMemoryKeyStorage>(copy->getKeyStorage()));
    EXPECT_EQ(storage, original->getKeyStorage());
    EXPECT_NE(expected, original->getData());
    EXPECT_EQ(2, storage->encryptions);
}

TEST(test_diversificaiton, av2_aes_padding_and_force_k2_boundaries)
{
    const auto secret = BufferHelper::fromHexString("00112233445566778899AABBCCDDEEFF");
    auto storage = std::make_shared<OpaqueAESStorage>(secret);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    auto method = std::make_shared<NXPAV2KeyDiversification>();
    key->setKeyDiversification(method);
    struct Vector { size_t size; bool force; const char *expected; };
    const Vector vectors[] = {
        {15, false, "5A3C7F6F0687F24F82DEE7EDA0970D08"},
        {16, false, "FEED9FBD36CDB16819A72D30BCF9240B"},
        {30, false, "7BCC3D0A4226870218312A7952012EA6"},
        {31, false, "21C28CD89BB3147F66C7DBD4851CAB20"},
        {31, true,  "A874988DDE7BAEFAF1B486E59F816655"},
    };
    for (const auto &vector : vectors)
    {
        ByteVector input(vector.size);
        for (size_t i = 0; i < input.size(); ++i)
            input[i] = static_cast<unsigned char>(i);
        method->setForceK2Use(vector.force);
        EXPECT_EQ(BufferHelper::fromHexString(vector.expected),
                  method->getDiversifiedKey(key, input));
    }
}

TEST(test_diversificaiton, opaque_legacy_methods_fail_instead_of_using_placeholder)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_DES);
    auto storage = std::make_shared<OpaqueAESStorage>(ByteVector(16, 0x11));
    key->setKeyStorage(storage);
    key->setKeyDiversification(std::make_shared<NXPAV1KeyDiversification>());
    auto copy = std::make_shared<DESFireKey>(*key);
    EXPECT_THROW(storage->diversifyKey(copy, ByteVector(8, 0x22)), LibLogicalAccessException);
    EXPECT_EQ(storage, copy->getKeyStorage());
    EXPECT_THROW(key->getKeyDiversification()->getDiversifiedKey(key, ByteVector(8, 0x22)),
                 LibLogicalAccessException);
}

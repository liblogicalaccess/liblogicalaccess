#include <gtest/gtest.h>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include "logicalaccess/bufferhelper.hpp"
#include "logicalaccess/plugins/crypto/signature_helper.hpp"
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

using namespace logicalaccess;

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

/**
 * DUOX ECC authentication (ISOGeneralAuthenticate), with a simulated card that does its own side
 * of the key exchange and checks the signature of the reader.
 */

#include <gtest/gtest.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/public_key.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/params.h>

#include <algorithm>
#include <memory>
#include <stdexcept>

using namespace logicalaccess;

namespace
{
constexpr CurveID CURVE = CurveID::NIST_P256;

PublicKey toPublicKey(const ECPoint &point)
{
    ByteVector encoded = encodeECPoint(CURVE, point);
    char group[]       = "prime256v1";
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, group, 0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, encoded.data(), encoded.size()),
        OSSL_PARAM_construct_end()};

    EVP_PKEY *key = nullptr;
    std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(
        EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr), EVP_PKEY_CTX_free);
    if (!context || EVP_PKEY_fromdata_init(context.get()) != 1 ||
        EVP_PKEY_fromdata(context.get(), &key, EVP_PKEY_PUBLIC_KEY, params) != 1)
        throw std::runtime_error("Cannot build the public key.");
    return PublicKey(key);
}

/// The card side of a reader-unilateral authentication without certificate.
class SimulatedCard : public ISO7816ReaderCardAdapter
{
  public:
    explicit SimulatedCard(const ECPoint &readerKey)
        : readerKey_(readerKey)
    {
    }

    ByteVector sendCommand(const ByteVector &apdu, long) override
    {
        ++commands;
        // 0x87: GENERAL AUTHENTICATE, from the data sheet of the card
        if (apdu.size() < 6 || apdu[1] != 0x87 || apdu.size() < 5u + apdu[4])
            throw std::runtime_error("Unexpected APDU.");
        const ByteVector data(apdu.begin() + 5, apdu.begin() + 5 + apdu[4]);
        return commands == 1 ? exchangeKeys(data) : checkReader(data);
    }

    int commands         = 0;
    bool readerIsGenuine = false;

  private:
    ByteVector exchangeKeys(const ByteVector &data)
    {
        // OptsA: unilateral, without certificate. Then 7C 43 85 41 and the ephemeral key.
        const ByteVector expected = {0x80, 0x02, 0x60, 0x00, 0x7C, 0x43, 0x85, 0x41};
        if (data.size() != expected.size() + 65 ||
            !std::equal(expected.begin(), expected.end(), data.begin()))
            throw std::runtime_error("Unexpected first step.");

        const ByteVector encodedA(data.begin() + 8, data.end());
        const ECPoint pointA    = decodeECPoint(CURVE, encodedA);
        const ECKeyPair own     = generateECKeyPair(CURVE);
        const ByteVector encodedB = encodeECPoint(CURVE, own.publicKey);
        keys_ = deriveSessionKeys(pointA, own.publicKey,
                                  deriveECDHSharedSecret(CURVE, own.privateKey, pointA));

        signed_ = {0xE0, 0xE0, 0x80, 0x02, 0x60, 0x00};
        signed_.insert(signed_.end(), encodedA.begin(), encodedA.end());
        signed_.insert(signed_.end(), encodedB.begin(), encodedB.end());

        ByteVector answer = {0x7C, 0x43, 0x85, 0x41};
        answer.insert(answer.end(), encodedB.begin(), encodedB.end());
        answer.insert(answer.end(), {0x90, 0x00});
        return answer;
    }

    ByteVector checkReader(const ByteVector &data)
    {
        // 7C len 86 len and the encrypted message
        if (data.size() < 20 || data[0] != 0x7C || data[2] != 0x86)
            throw std::runtime_error("Unexpected second step.");
        ByteVector message = AESHelper::AESDecrypt(ByteVector(data.begin() + 4, data.end()),
                                                   keys_.encKey, ByteVector(16, 0x00));
        while (!message.empty() && message.back() == 0x00)
            message.pop_back();
        message.pop_back(); // 0x80 padding
        if (message.size() < 2 || message[0] != 0xE0 || message[1] != 0xE0)
            throw std::runtime_error("Unexpected message.");

        const ByteVector signature(message.begin() + 2, message.end());
        readerIsGenuine = verifyECDSA(CURVE, toPublicKey(readerKey_), signed_,
                                      decodeECDSASignatureDER(signature));

        ByteVector reply = {0xE1, 0xE1, 0x00, 0x80}; // Marker, empty OptsB, padding
        reply.resize(16, 0x00);
        reply = AESHelper::AESEncrypt(reply, keys_.encKey, ByteVector(16, 0x00));
        ByteVector answer = {0x7C, 0x12, 0x82, 0x10};
        answer.insert(answer.end(), reply.begin(), reply.end());
        answer.insert(answer.end(), {0x90, 0x00});
        return answer;
    }

    ECPoint readerKey_;
    SessionKeys keys_;
    ByteVector signed_;
};

class DUOXAuthentication : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        commands_.setChip(chip_);
        commands_.setReaderCardAdapter(card_);
    }

    void authenticate(const ByteVector &privateKey)
    {
        commands_.isoGeneralAuthenticate(0, 0, CURVE, false, false, 0, 0, privateKey, ByteVector());
    }

    const ECKeyPair reader_              = generateECKeyPair(CURVE);
    std::shared_ptr<DUOXChip> chip_      = std::make_shared<DUOXChip>();
    std::shared_ptr<SimulatedCard> card_ = std::make_shared<SimulatedCard>(reader_.publicKey);
    DUOXISO7816Commands commands_;
};
}

TEST_F(DUOXAuthentication, UnilateralSendsTheSignatureOfTheReader)
{
    ASSERT_NO_THROW(authenticate(reader_.privateKey));
    EXPECT_EQ(2, card_->commands);
    EXPECT_TRUE(card_->readerIsGenuine);
}

TEST_F(DUOXAuthentication, UnilateralRequiresAKeyOfTheCurve)
{
    EXPECT_THROW(authenticate(ByteVector()), LibLogicalAccessException);
    EXPECT_THROW(authenticate(ByteVector(16, 0x01)), LibLogicalAccessException);
    EXPECT_EQ(0, card_->commands); // Refused before anything is sent
}

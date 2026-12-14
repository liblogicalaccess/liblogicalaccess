#include <gtest/gtest.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefci.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefcidecryptor.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefciprocessor.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgoogletimestamp.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaputils.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>

using namespace logicalaccess;

namespace
{

constexpr std::uint64_t ISSUANCE   = 0x0060000000; // 2021-01-14
constexpr std::uint64_t EXPIRATION = 0x0080000000; // 2038-01-19
constexpr std::uint64_t REFERENCE  = 0x0070000000; // 2029-07-15

NedapConfiguration makeAppleConfiguration(NedapCredentialApplication application)
{
    NedapConfiguration configuration;
    configuration.walletType  = NedapWalletType::Apple;
    configuration.application = application;
    configuration.usage = application == NedapCredentialApplication::CredentialExpress ||
                                  application == NedapCredentialApplication::ThirdPartyExpress
                              ? NedapCredentialUsage::Express
                              : NedapCredentialUsage::UserAuthentication;
    configuration.authenticationMode = application == NedapCredentialApplication::CredentialExpress ||
                                               application == NedapCredentialApplication::Credential
                                           ? NedapAuthenticationMode::Diversified
                                           : NedapAuthenticationMode::StaticKey;

    configuration.apple.terminalCapabilitiesIdentifier = NedapAppleTCI{{0x12, 0x34, 0x56}};
    configuration.apple.communicationMode              = CM_ENCRYPT;

    if (configuration.authenticationMode == NedapAuthenticationMode::Diversified)
    {
        configuration.apple.randomKeyReference.fill(0x11);
        configuration.apple.diversificationKeyReference.fill(0x22);
    }
    else
    {
        configuration.apple.authenticationKeyReference.fill(0x33);
    }

    return configuration;
}

NedapConfiguration makeGoogleConfiguration()
{
    NedapConfiguration configuration;
    configuration.walletType = NedapWalletType::Google;

    configuration.google.dfName = {0xA0, 0x00, 0x00, 0x03, 0x96};
    configuration.google.diversificationKeyReference.fill(0x22);
    configuration.google.communicationMode  = CM_ENCRYPT;
    configuration.google.timestampPolicy    = NedapTimestampPolicy::ReferenceDate;
    configuration.google.referenceTimestamp = REFERENCE;

    return configuration;
}

void appendTimestamp(ByteVector &buffer, std::uint64_t timestamp)
{
    for (int shift = 32; shift >= 0; shift -= 8)
        buffer.push_back(static_cast<std::uint8_t>(timestamp >> shift));
}

ByteVector makePlainFci(std::uint64_t issuance = ISSUANCE, std::uint64_t expiration = EXPIRATION)
{
    ByteVector fci = {0x6F, 0x17, 0x85, 0x15, 0x14, 0x02, 0x0C,       // tags, Info, PDCap1
                      0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x01}; // UID, version
    appendTimestamp(fci, issuance);
    appendTimestamp(fci, expiration);
    return fci;
}

ByteVector makeEncryptedFci(const NedapAes128Key &key, const ByteVector &plaintext)
{
    const ByteVector keyBytes(key.begin(), key.end());
    const ByteVector iv(16, 0x5A);

    // ISO/IEC 7816-4 padding to the AES block size.
    ByteVector padded(plaintext);
    padded.push_back(0x80);
    padded.resize((padded.size() + 15) / 16 * 16, 0x00);

    const ByteVector ciphertext = AESHelper::AESEncrypt(padded, keyBytes, iv);

    ByteVector authenticated(iv);
    authenticated.insert(authenticated.end(), ciphertext.begin(), ciphertext.end());
    const ByteVector mac = openssl::CMACCrypto::cmac(keyBytes, "aes", authenticated);

    ByteVector envelope = {0xC0, static_cast<std::uint8_t>(authenticated.size() + 8)};
    envelope.insert(envelope.end(), authenticated.begin(), authenticated.end());
    envelope.insert(envelope.end(), mac.begin(), mac.begin() + 8);
    return envelope;
}

} // namespace

// ----------------------------------------
// Configuration
// ----------------------------------------

TEST(test_nedapmobileaccess, apple_accepts_every_credential_application)
{
    for (const auto application :
         {NedapCredentialApplication::CredentialExpress, NedapCredentialApplication::Credential,
          NedapCredentialApplication::ThirdPartyExpress, NedapCredentialApplication::ThirdParty})
    {
        EXPECT_NO_THROW(makeAppleConfiguration(application).validate());
    }
}

TEST(test_nedapmobileaccess, rejects_application_with_incompatible_authentication_mode)
{
    auto configuration = makeAppleConfiguration(NedapCredentialApplication::Credential);
    configuration.authenticationMode = NedapAuthenticationMode::StaticKey;
    configuration.apple.authenticationKeyReference.fill(0x33);
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, rejects_application_with_incompatible_usage)
{
    auto configuration  = makeAppleConfiguration(NedapCredentialApplication::ThirdPartyExpress);
    configuration.usage = NedapCredentialUsage::UserAuthentication;
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, rejects_unknown_wallet)
{
    auto configuration       = makeAppleConfiguration(NedapCredentialApplication::CredentialExpress);
    configuration.walletType = NedapWalletType::Unknown;
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, apple_rejects_missing_tci)
{
    auto configuration = makeAppleConfiguration(NedapCredentialApplication::CredentialExpress);
    configuration.apple.terminalCapabilitiesIdentifier.fill(0);
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, apple_diversified_requires_random_key)
{
    auto configuration = makeAppleConfiguration(NedapCredentialApplication::CredentialExpress);
    configuration.apple.randomKeyReference.fill(0);
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, apple_static_key_does_not_require_random_key)
{
    const auto configuration = makeAppleConfiguration(NedapCredentialApplication::ThirdPartyExpress);
    ASSERT_TRUE(NedapUtils::isKeyEmpty(configuration.apple.randomKeyReference));
    EXPECT_NO_THROW(configuration.validate());
}

TEST(test_nedapmobileaccess, google_valid_configuration)
{
    EXPECT_NO_THROW(makeGoogleConfiguration().validate());
}

TEST(test_nedapmobileaccess, google_rejects_missing_diversification_key)
{
    auto configuration = makeGoogleConfiguration();
    configuration.google.diversificationKeyReference.fill(0);
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, google_encrypted_fci_requires_protection_key)
{
    auto configuration                     = makeGoogleConfiguration();
    configuration.google.fciProtectionMode = NedapFCIProtectionMode::Encrypted;
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

TEST(test_nedapmobileaccess, google_rejects_unknown_communication_mode)
{
    auto configuration                     = makeGoogleConfiguration();
    configuration.google.communicationMode = CM_UNKNOWN;
    EXPECT_THROW(configuration.validate(), LibLogicalAccessException);
}

// ----------------------------------------
// Google FCI
// ----------------------------------------

TEST(test_nedapmobileaccess, plain_fci_is_parsed)
{
    NedapGoogleFCI fci;
    ASSERT_TRUE(NedapGoogleFCIParser::parse(makePlainFci(), fci));

    EXPECT_EQ(fci.info, 0x14);
    EXPECT_EQ(fci.uid[0], 0x04);
    EXPECT_EQ(fci.uid[6], 0x66);
    EXPECT_EQ(fci.versionIdentifier, 0x01);
    EXPECT_EQ(fci.issuanceTimestamp, ISSUANCE);
    EXPECT_EQ(fci.expirationTimestamp, EXPIRATION);
}

TEST(test_nedapmobileaccess, malformed_fci_is_rejected)
{
    NedapGoogleFCI fci;

    ByteVector truncated = makePlainFci();
    truncated.pop_back();
    EXPECT_FALSE(NedapGoogleFCIParser::parse(truncated, fci));

    ByteVector unsupportedProfile = makePlainFci();
    unsupportedProfile[4]         = 0x15; // Info
    EXPECT_FALSE(NedapGoogleFCIParser::parse(unsupportedProfile, fci));
}

TEST(test_nedapmobileaccess, timestamp_validation)
{
    const auto validate = [](std::uint64_t issuance, std::uint64_t expiration, bool allowZeroExpiration) {
        return NedapGoogleTimestampValidator::validate(issuance, expiration, NedapTimestampPolicy::ReferenceDate,
                                                       REFERENCE, allowZeroExpiration)
            .status;
    };

    EXPECT_EQ(validate(ISSUANCE, EXPIRATION, false), NedapTimestampValidationStatus::Valid);
    EXPECT_EQ(validate(ISSUANCE, REFERENCE - 1, false), NedapTimestampValidationStatus::Expired);
    EXPECT_EQ(validate(REFERENCE + 1, EXPIRATION, false), NedapTimestampValidationStatus::AuthenticationRequired);
    EXPECT_EQ(validate(EXPIRATION, ISSUANCE, false), NedapTimestampValidationStatus::InvalidTimestamp);
    EXPECT_EQ(validate(ISSUANCE, 0, false), NedapTimestampValidationStatus::InvalidTimestamp);
    EXPECT_EQ(validate(ISSUANCE, 0, true), NedapTimestampValidationStatus::ZeroExpirationAccepted);
}

TEST(test_nedapmobileaccess, plain_fci_is_processed)
{
    const auto result = NedapGoogleFCIProcessor::process(makePlainFci(), makeGoogleConfiguration());

    EXPECT_TRUE(result.success()) << result.message;
    EXPECT_EQ(result.information.expirationTimestamp, EXPIRATION);
}

TEST(test_nedapmobileaccess, expired_fci_is_reported)
{
    const auto result =
        NedapGoogleFCIProcessor::process(makePlainFci(ISSUANCE, REFERENCE - 1), makeGoogleConfiguration());

    EXPECT_TRUE(result.isExpired());
}

TEST(test_nedapmobileaccess, encrypted_fci_round_trip)
{
    auto configuration                     = makeGoogleConfiguration();
    configuration.google.fciProtectionMode = NedapFCIProtectionMode::Encrypted;
    configuration.google.fciProtectionKeyReference.fill(0x44);

    const ByteVector envelope = makeEncryptedFci(configuration.google.fciProtectionKeyReference, makePlainFci());

    const auto decrypted = NedapGoogleFCIDecryptor::decrypt(envelope, configuration.google.fciProtectionKeyReference);
    ASSERT_TRUE(decrypted.success()) << decrypted.message;
    EXPECT_EQ(decrypted.plaintext, makePlainFci());

    const auto result = NedapGoogleFCIProcessor::process(envelope, configuration);
    EXPECT_TRUE(result.success()) << result.message;
}

TEST(test_nedapmobileaccess, tampered_encrypted_fci_fails_integrity_check)
{
    NedapAes128Key key;
    key.fill(0x44);

    ByteVector envelope = makeEncryptedFci(key, makePlainFci());
    envelope[20] ^= 0x01; // inside the ciphertext (C0, length, 16-byte IV come first)

    EXPECT_EQ(NedapGoogleFCIDecryptor::decrypt(envelope, key).status,
              NedapFCIDecryptionStatus::IntegrityCheckFailed);
}

TEST(test_nedapmobileaccess, encrypted_fci_rejected_when_plain_expected)
{
    auto configuration = makeGoogleConfiguration();
    configuration.google.fciProtectionMode = NedapFCIProtectionMode::Plain;

    NedapAes128Key key;
    key.fill(0x44);

    const auto result = NedapGoogleFCIProcessor::process(makeEncryptedFci(key, makePlainFci()), configuration);
    EXPECT_EQ(result.status, NedapGoogleFCIProcessingStatus::InvalidFci);
}

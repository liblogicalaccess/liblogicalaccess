/**
 * \file basic_duox.cpp
 * \brief Real card DUOX key management integration tests.
 *
 * Tests :
 *  - CommitReaderID input validation and AuthenticateEV2NonFirst key store fallback
 *  - ECC key pair generation (NIST P-256, BrainpoolP256r1), private key import and metadata update
 *  - CA Root Key creation and ECC public key export
 *  - GetKeySettings (application and PICC level) and ECC / CA Root Key metadata
 *  - ChangeKey, ChangeKeyEV2 and their interoperability
 *
 * SAFETY :
 *  - The PICC is erased only when no protected (pre-provisioned) application is present
 *  - Only the dedicated test application is created, modified and deleted
 *  - The PICC Master Key is never changed : ChangeKey tests only target keys of the test application
 */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>

#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>

#include <common/duox_test_card.hpp>
#include <common/test_reader.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>
#include <common/test_assert.hpp>

/*
 * This executable serves both as a functional test suite and as a usage example for DUOX commands
 * The operations exercised here are representative of real application workflows
 * while the test-specific safety restrictions keep all destructive operations isolated to the dedicated test application
 *
 * Safety model :
 *   - Only DUOX_TEST_APPLICATION_AID may be created/deleted
 *   - PICC-level authentication is used only for test-application lifecycle
 *   - PICC Master Key is never modified
 *   - ECC operations are restricted to the dedicated test application
 *   - ChangeKey tests may modify only application key 1
 *   - The test application is automatically removed after the test run
 */

using namespace basic_test;

// ==============================================
// Configuration
// ==============================================

namespace
{
using duoxtest::PICC_LEVEL_AID;

// EraseCard provides a clean NV-memory baseline for the test suite (refused when a protected application is present)
// DeleteTestApplications is intended for cases where preserving unrelated card content is required
constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

// Dedicated test application. This application must never be provisioned for any other
// purpose
constexpr std::uint32_t DUOX_TEST_APPLICATION_AID = 0x123456;

// Authentication keys
// Authenticate using PICC master key number 0
constexpr std::uint8_t PICC_MASTER_KEY_NO = duoxtest::DEFAULT_PICC_MASTER_KEY_NO;
// Authenticate using key number 0 of DUOX_TEST_APPLICATION_AID
constexpr std::uint8_t TEST_APPLICATION_AUTH_KEY_NO = 0;

// ECC key slots
// ECC private key slot inside the dedicated test application
constexpr std::uint8_t TEST_ECC_KEY_SLOT_P256      = 0x00; // DUOX ECC key slot 0
constexpr std::uint8_t TEST_ECC_KEY_SLOT_BRAINPOOL = 0x01;
constexpr std::uint8_t TEST_ECC_KEY_SLOT_IMPORT    = 0x02;
constexpr std::uint8_t TEST_ECC_KEY_SLOT_METADATA  = 0x03;

// ECC configuration
constexpr std::uint32_t DUOX_TEST_KUC_LIMIT  = 0;      // No key-usage limit
constexpr std::uint16_t DUOX_TEST_KEY_POLICY = 0x0000; // No ECC operation enabled

constexpr auto DUOX_COMM_MODE = logicalaccess::CM_ENCRYPT;

constexpr std::uint8_t DUOX_TEST_WRITE_AR  = 0x0E; // Free access
constexpr std::uint8_t DUOX_COMM_MODE_BITS = static_cast<std::uint8_t>(DUOX_COMM_MODE) << 4;
constexpr std::uint8_t DUOX_TEST_WRITE_ACCESS = DUOX_TEST_WRITE_AR | DUOX_COMM_MODE_BITS; // Free access

// CA Root Key
// CA Root Key slot inside the dedicated test application
constexpr std::uint8_t TEST_CA_ROOT_KEY_SLOT = 0;
// No CA Root Key access rights enabled by default
constexpr std::uint16_t DUOX_TEST_CA_ACCESS_RIGHTS = 0x0000;
// CA Root Key WriteAccess
constexpr std::uint8_t DUOX_TEST_CA_WRITE_ACCESS = DUOX_TEST_WRITE_AR | DUOX_COMM_MODE_BITS;
// CA Root Key ReadAccess
constexpr std::uint8_t DUOX_TEST_CA_READ_ACCESS = DUOX_TEST_WRITE_AR | DUOX_COMM_MODE_BITS;
// Certificate revocation disabled
constexpr std::uint8_t DUOX_TEST_CA_CRL_FILE      = 0x00;
constexpr std::uint32_t DUOX_TEST_CA_CRL_FILE_AID = 0x000000;
// A recognizable test issuer
const ByteVector DUOX_TEST_CA_ISSUER{'D', 'U', 'O', 'X', '-', 'T', 'E', 'S', 'T'};

// GetKeySettings
constexpr auto GET_KEY_SETTINGS_DEFAULT = logicalaccess::DUOXKeySettingsOption::KeySettings;
constexpr auto GET_KEY_SETTINGS_ECC_PRIVATE_KEY = logicalaccess::DUOXKeySettingsOption::ECCPrivateKeyMetadata;
constexpr auto GET_KEY_SETTINGS_CA_ROOT_KEY = logicalaccess::DUOXKeySettingsOption::CARootKeyMetadata;

constexpr std::size_t EXPECTED_P256_PUBLIC_KEY_SIZE   = 65U;
constexpr std::size_t EXPECTED_ECC_METADATA_COUNT     = 4U;
constexpr std::size_t EXPECTED_CA_ROOT_METADATA_COUNT = 1U;

// GetKeySettings MaxNoOfKeys byte : bits 7..6 = key type (DESFireKeyType values)
// DF_KEY_AES = AES-128 (0x80), DF_KEY_AES256 = AES-256 (0xC0)
constexpr std::uint8_t KEY_TYPE_AES128 = logicalaccess::DF_KEY_AES;
constexpr std::uint8_t KEY_TYPE_AES256 = logicalaccess::DF_KEY_AES256;

// ChangeKey
constexpr std::uint8_t SAFE_CHANGE_KEY_NO = 1;

// These are deliberately different from the real authentication key
const ByteVector CHANGE_KEY_VALUE_A{0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                                    0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};

const ByteVector CHANGE_KEY_VALUE_B{0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
                                    0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F};

const ByteVector CHANGE_KEY_VALUE_C{0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37,
                                    0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F};

// ==============================================
// Keys
// ==============================================

std::shared_ptr<logicalaccess::DESFireKey> createTestApplicationAuthKey()
{
    // Actual key provisioned in the dedicated test application (only 0 by default)
    return duoxtest::makeKey(duoxtest::ZERO_AES128_KEY_HEX);
}

std::shared_ptr<logicalaccess::DESFireKey> makeTestAESKey(const ByteVector &value, std::uint8_t version)
{
    require(value.size() == 16, "Internal test error : AES test key must be 16 bytes.");

    return duoxtest::makeKey(logicalaccess::BufferHelper::getHex(value), logicalaccess::DF_KEY_AES, version);
}

// ==============================================
// DUOX test context
// ==============================================

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{"ManageKeyPair", DUOX_TEST_APPLICATION_AID}};
    // Test PICC Master Key : must match the actual AES PICC Master Key provisioned on the test card
    return configuration;
}

// Shared DUOX card management + the ManageKeyPair safety checks
class DUOXTestContext : public duoxtest::DUOXTestCard
{
  public:
    explicit DUOXTestContext(const std::shared_ptr<logicalaccess::Chip> &chip)
        : DUOXTestCard(chip, createCardConfiguration())
    {
    }

    void selectTestApplication()
    {
        selectApplication(DUOX_TEST_APPLICATION_AID);
    }

    void authenticateTestApplication()
    {
        authenticateApplication(DUOX_TEST_APPLICATION_AID, TEST_APPLICATION_AUTH_KEY_NO, createTestApplicationAuthKey());
        assertTestApplicationContext();
    }

    void assertTestApplicationContext() const
    {
        const auto state = crypto();
        require(state->d_currentAid == DUOX_TEST_APPLICATION_AID,
                "SAFETY FAILURE : current AID is not the dedicated DUOX test application.");
        require(state->d_auth_method == logicalaccess::CryptoMethod::CM_DUOX,
                "Safety check failed : active authentication is not DUOX.");
        require(state->d_currentKeyNo == TEST_APPLICATION_AUTH_KEY_NO,
                "Safety check failed : application key 0 is not authenticated.");
    }

    void assertChangeKeyContext(std::uint8_t keyNo) const
    {
        const auto state = crypto();
        require(state->d_currentAid == DUOX_TEST_APPLICATION_AID,
                "SAFETY FAILURE : ChangeKey is outside the dedicated test application.");
        require(logicalaccess::usesEV2Crypto(state->d_auth_method),
            "ChangeKey safety check : active authentication does not use EV2 crypto.");
        require(state->d_currentKeyNo == TEST_APPLICATION_AUTH_KEY_NO,
                "SAFETY FAILURE : ChangeKey requires application key 0.");
        require(keyNo != PICC_MASTER_KEY_NO,
            "SAFETY FAILURE : PICC Master Key may never be modified.");
        require(keyNo != TEST_APPLICATION_AUTH_KEY_NO,
            "SAFETY FAILURE : application authentication key may never be modified.");
        require(keyNo == SAFE_CHANGE_KEY_NO,
            "SAFETY FAILURE : only dedicated application key 1 may be modified.");
    }

    void restoreTestAuthentication()
    {
        authenticateTestApplication();
    }
};

// ==============================================
// Safety / diagnostics
// ==============================================

/*
 * The test suite permits destructive operations ONLY on DUOX_TEST_APPLICATION_AID
 *
 * No other application and no PICC data are intentionally modified,
 * except the PICC-level authentication required to create/delete the dedicated test application
 */
void printTestSafetyPolicy(const DUOXTestContext &context)
{
    context.printSafetyPolicy({{"ChangeKey", "APPLICATION KEY 1 ONLY"},
                               {"SetConfiguration", "DISABLED"},
                               {"Key-set operations", "DISABLED"},
                               {"ManageKeyPair", "ONLY after explicit test-AID authentication"}});
}


// ==============================================
// Test helpers
// ==============================================

void requireAESKeySettings(const logicalaccess::DUOXKeySettings &settings,
                           std::uint8_t expectedKeyCount, bool expectedPiccLevel)
{
    require(settings.responseType == logicalaccess::DUOXKeySettingsOption::KeySettings,
            "DUOX GetKeySettings returned an unexpected response type.");
    require(settings.piccLevel == expectedPiccLevel,
            "DUOX GetKeySettings returned an unexpected PICC-level state.");
    require(settings.numberOfKeys == expectedKeyCount,
            "DUOX GetKeySettings returned an unexpected number of keys : "
            "expected " + std::to_string(expectedKeyCount) + " , received " + std::to_string(settings.numberOfKeys) + ".");
    require(settings.keyType == KEY_TYPE_AES128 || settings.keyType == KEY_TYPE_AES256,
            "DUOX GetKeySettings returned an invalid AES key type.");
    require(!settings.hasApplicationKeySetSettings,
            "DUOX GetKeySettings unexpectedly returned application key-set settings.");
}

void requireEV2TestAuthentication(DUOXTestContext &context, std::uint8_t keyNo = TEST_APPLICATION_AUTH_KEY_NO)
{
    const auto crypto = context.crypto();
    require(crypto->d_currentAid == DUOX_TEST_APPLICATION_AID, "SAFETY FAILURE: unexpected current AID.");
    require(crypto->d_currentKeyNo == keyNo, "Unexpected authenticated key number.");
    require(logicalaccess::usesEV2Crypto(crypto->d_auth_method), "Expected an authentication method using EV2 crypto.");
}

void authenticateWithKey(DUOXTestContext &context, std::uint8_t keyNo,
                         const std::shared_ptr<logicalaccess::DESFireKey> &key)
{
    context.duox()->authenticateEV2First(keyNo, key);
    requireEV2TestAuthentication(context, keyNo);
}

/** \brief Changes a test application key, authenticates with the new key and restores the original key. */
void changeAndVerifyKey(DUOXTestContext &context, std::uint8_t keyNo, std::uint8_t keySetNo,
                        const std::shared_ptr<logicalaccess::DESFireKey> &key, bool useEV2Command)
{
    context.assertChangeKeyContext(keyNo);

    if (useEV2Command)
        context.duox()->changeKeyEV2(keySetNo, keyNo, key);
    else
        context.duox()->changeKey(keyNo, key);

    authenticateWithKey(context, keyNo, key);

    context.restoreTestAuthentication();
}

// ==============================================
// ManageKeyPair tests
// ==============================================

// -------------------------------------------------------------------------
// TEST 0 - AuthenticateEV2NonFirst using the crypto key store fallback
// -------------------------------------------------------------------------
void testAuthenticateEV2NonFirst(DUOXTestContext &context)
{
    constexpr std::uint8_t TEST_KEY_SLOT = 0;
    constexpr std::uint8_t TEST_KEY_NO   = TEST_APPLICATION_AUTH_KEY_NO;

    const auto crypto = context.crypto();

    const auto storedKey = crypto->getKey(TEST_KEY_SLOT, TEST_KEY_NO);

    requireNonNull(storedKey, "AuthenticateEV2NonFirst test failed : "
                       "DESFireCrypto::getKey() returned null for the test application's authentication key.");

    require(storedKey->getKeyType() == logicalaccess::DF_KEY_AES,
            "AuthenticateEV2NonFirst test failed : key returned by DESFireCrypto has the wrong key type.");

    log::pass("DESFireCrypto contains the expected authentication key.");

    // Do NOT pass testAuthKey here : this is specifically testing the fallback path that
    // retrieves the authentication key from DESFireCrypto
    context.duox()->authenticateEV2NonFirst(TEST_KEY_NO);

    log::pass("AuthenticateEV2NonFirst succeeded using the crypto key store fallback.");

    // AuthenticateEV2NonFirst must not change the selected application
    const auto cryptoAfterAuth = context.crypto();

    if (!cryptoAfterAuth)
        throw TestFailure("AuthenticateEV2NonFirst test failed : crypto context became null after authentication.");

    if (cryptoAfterAuth->d_currentAid != DUOX_TEST_APPLICATION_AID)
        throw TestFailure("SAFETY FAILURE : AuthenticateEV2NonFirst changed the current application.");

    log::pass("Current AID remains the dedicated DUOX test application.");
}

// -------------------------------------------------------------------------
// TEST 1 - Generate NIST P-256
// -------------------------------------------------------------------------
void testGenerateP256(DUOXTestContext &context)
{

    const auto publicKey = context.duox()->manageKeyPair(
        TEST_ECC_KEY_SLOT_P256, logicalaccess::DUOXManageKeyPairOption::GenerateKeyPair,
        logicalaccess::CurveID::NIST_P256, DUOX_TEST_KEY_POLICY, DUOX_TEST_WRITE_ACCESS,
        DUOX_TEST_KUC_LIMIT);

    require(!publicKey.empty(),
            "DUOX NIST P-256 generation returned an empty public key.");

    log::pass("NIST P-256 key pair generated.");
    log::info("Public key size : " + std::to_string(publicKey.size()) + " bytes");
}

// -------------------------------------------------------------------------
// TEST 2 - Generate brainpoolP256r1 in another ECC slot
// -------------------------------------------------------------------------
void testGenerateBrainpool(DUOXTestContext &context)
{

    const auto publicKey = context.duox()->manageKeyPair(
        TEST_ECC_KEY_SLOT_BRAINPOOL,
        logicalaccess::DUOXManageKeyPairOption::GenerateKeyPair,
        logicalaccess::CurveID::BRAINPOOL_P256R1, DUOX_TEST_KEY_POLICY,
        DUOX_TEST_WRITE_ACCESS, DUOX_TEST_KUC_LIMIT);

    require(!publicKey.empty(), "DUOX Brainpool P-256 R1 generation returned an empty public key.");

    log::pass("Brainpool P-256 R1 key pair generated.");
    log::info("Public key size : " + std::to_string(publicKey.size()) + " bytes");
}

// -------------------------------------------------------------------------
// TEST 3 - Import a 32-byte P-256 private key
// -------------------------------------------------------------------------
void testImportP256(DUOXTestContext &context)
{

    // P-256 private scalar d = 1, encoded as a 32-byte big-endian value
    const ByteVector privateKey{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};

    require(privateKey.size() == 32, "Internal test error : P-256 private key must be exactly 32 bytes.");

    const auto result = context.duox()->manageKeyPair(
        TEST_ECC_KEY_SLOT_IMPORT,
        logicalaccess::DUOXManageKeyPairOption::ImportPrivateKey,
        logicalaccess::CurveID::NIST_P256, DUOX_TEST_KEY_POLICY, DUOX_TEST_WRITE_ACCESS,
        DUOX_TEST_KUC_LIMIT, privateKey);

    // ImportPrivateKey is not expected to return a generated public key through this API
    require(result.empty(), "DUOX P-256 private key import returned unexpected response data.");

    log::pass("P-256 private key imported.");
}


// -------------------------------------------------------------------------
// TEST 4 - Update metadata of an existing ECC key
// -------------------------------------------------------------------------
void testUpdateMetadata(DUOXTestContext &context)
{

    /*
     * Test 4 is intentionally self-contained :
     * Ensure the dedicated metadata-test slot contains an ECC key before attempting to update its metadata
     * 
     * Do not rely on TEST 1/2 having been executed before this test !
     */

    log::info(std::string("Preparing ECC key slot ") + hexValue(TEST_ECC_KEY_SLOT_METADATA) + " for metadata update...");

    const auto publicKey = context.duox()->manageKeyPair(
        TEST_ECC_KEY_SLOT_METADATA,
        logicalaccess::DUOXManageKeyPairOption::GenerateKeyPair,
        logicalaccess::CurveID::NIST_P256, DUOX_TEST_KEY_POLICY, DUOX_TEST_WRITE_ACCESS,
        DUOX_TEST_KUC_LIMIT);

    require(!publicKey.empty(), "DUOX metadata test setup failed : ECC key generation returned an empty public key.");

    log::info("ECC key successfully created in dedicated metadata-test slot.");

    const auto result = context.duox()->manageKeyPair(
        TEST_ECC_KEY_SLOT_METADATA,
        logicalaccess::DUOXManageKeyPairOption::UpdateMetadata,
        logicalaccess::CurveID::NIST_P256, DUOX_TEST_KEY_POLICY, DUOX_TEST_WRITE_ACCESS,
        DUOX_TEST_KUC_LIMIT);

    // UpdateMetadata is not expected to return any response data
    require(result.empty(), "ECC metadata update returned unexpected response data.");

    log::pass("ECC key metadata updated.");
}

// -------------------------------------------------------------------------
// TEST 5 - Create a CA Root Key
// -------------------------------------------------------------------------
void testCreateCARootKey(DUOXTestContext &context)
{
    // Exercise the interaction between ManageKeyPair and ManageCARootKey by generating a
    // public key and using it immediately as the CA Root Key input

    /*
     * Generate a fresh P-256 key pair and use its public key as the input for ManageCARootKey
     *
     * This verifies that a public key returned by ManageKeyPair can be consumed directly by ManageCARootKey
     */
    const auto publicKey = context.duox()->manageKeyPair(
        TEST_ECC_KEY_SLOT_P256, logicalaccess::DUOXManageKeyPairOption::GenerateKeyPair,
        logicalaccess::CurveID::NIST_P256, DUOX_TEST_KEY_POLICY, DUOX_TEST_WRITE_ACCESS,
        DUOX_TEST_KUC_LIMIT);

    require(publicKey.size() == EXPECTED_P256_PUBLIC_KEY_SIZE,
            "DUOX CA Root Key test setup failed : generated P-256 public key must be exactly 65 bytes.");
    require(publicKey[0] == 0x04, "DUOX CA Root Key test setup failed : generated public "
                                  "key is not an uncompressed ECC public key.");

    context.duox()->manageCARootKey(
        TEST_CA_ROOT_KEY_SLOT, logicalaccess::CurveID::NIST_P256,
        DUOX_TEST_CA_ACCESS_RIGHTS, DUOX_TEST_CA_WRITE_ACCESS, DUOX_TEST_CA_READ_ACCESS,
        DUOX_TEST_CA_CRL_FILE, DUOX_TEST_CA_CRL_FILE_AID, publicKey, DUOX_TEST_CA_ISSUER);

    log::pass("CA Root Key created successfully.");
}

// -------------------------------------------------------------------------
// TEST 6 - Export ECC public key
// -------------------------------------------------------------------------
void testExportKey(DUOXTestContext &context)
{

    const auto key = context.duox()->exportKey(TEST_CA_ROOT_KEY_SLOT, DUOX_COMM_MODE);

    require(key.size() == EXPECTED_P256_PUBLIC_KEY_SIZE,
            "DUOX ExportKey returned an invalid P-256 public key size.");
    require(key[0] == 0x04,
        "DUOX ExportKey returned a P-256 public key which is not encoded as an uncompressed ECC point.");

    log::pass("DUOX P-256 public key exported successfully.");
    log::info("Exported public key size : " + std::to_string(key.size()) + " bytes");
}

// -------------------------------------------------------------------------
// TEST 7 - Get base key settings
// -------------------------------------------------------------------------
void testApplicationKeySettings(DUOXTestContext &context)
{

    const auto settings = context.duox()->getKeySettings();

    // The test application was created with : createApplication(AID, KS_DEFAULT, 2, DF_KEY_AES)
    // Therefore it must contain exactly two AES keys
    requireAESKeySettings(settings, 2, false);
    // The application was created without an application key-set configuration
    // so the response should contain only the two base bytes

    require(settings.eccPrivateKeys.empty(),
            "DUOX base GetKeySettings unexpectedly returned ECC metadata.");
    require(settings.caRootKeys.empty(),
            "DUOX base GetKeySettings unexpectedly returned CA Root Key metadata.");

    log::pass("DUOX application key settings retrieved successfully.");
    log::field("Number of keys", static_cast<unsigned int>(settings.numberOfKeys));
    log::field("Key type", hexValue(settings.keyType));
}

// -------------------------------------------------------------------------
// TEST 8 - Verify default GetKeySettings overload
// -------------------------------------------------------------------------
void testDefaultKeySettings(DUOXTestContext &context)
{

    const auto defaultSettings = context.duox()->getKeySettings();
    const auto explicitSettings = context.duox()->getKeySettings(GET_KEY_SETTINGS_DEFAULT);

    require(defaultSettings.responseType == explicitSettings.responseType,
            "DUOX GetKeySettings() and GetKeySettings(0x00) returned different response types.");
    require(defaultSettings.piccLevel == explicitSettings.piccLevel,
            "DUOX GetKeySettings() and GetKeySettings(0x00) returned different PICC-level state.");
    require(defaultSettings.keySettings == explicitSettings.keySettings,
            "DUOX GetKeySettings() and GetKeySettings(0x00) returned different KeySettings values.");
    require(defaultSettings.maxNoOfKeys == explicitSettings.maxNoOfKeys,
            "DUOX GetKeySettings() and GetKeySettings(0x00) returned different MaxNoOfKeys values.");
    require(defaultSettings.numberOfKeys == explicitSettings.numberOfKeys,
        "DUOX GetKeySettings() and GetKeySettings(0x00) returned different key counts.");
    require(defaultSettings.keyType == explicitSettings.keyType,
        "DUOX GetKeySettings() and GetKeySettings(0x00) returned different key types.");
    require(defaultSettings.hasApplicationKeySetSettings == explicitSettings.hasApplicationKeySetSettings,
            "DUOX GetKeySettings() and GetKeySettings(0x00) returned different application key-set state.");

    log::pass("Default GetKeySettings overload behaves identically to option 0x00.");
}

// -------------------------------------------------------------------------
// TEST 9 - Get ECC private key metadata
// -------------------------------------------------------------------------
void testECCMetadata(DUOXTestContext &context)
{
    // Note that the order of entries returned by GetKeySettings is not used as part of
    // the semantic test We don't explicitly identify each key by its KeyNo
    /*
     * The test application is expected to contain exactly four ECC private key metadata
     * entries : KeyNo 0 : generated NIST P-256 KeyNo 1 : generated Brainpool P-256 R1
     *   KeyNo 2 : imported NIST P-256
     *   KeyNo 3 : metadata update test key
     * Do not rely on the order in which the card returns these entries
     * The semantic identifier is entry.keyNo
     */

    const auto settings = context.duox()->getKeySettings(GET_KEY_SETTINGS_ECC_PRIVATE_KEY);

    require(settings.responseType == logicalaccess::DUOXKeySettingsOption::ECCPrivateKeyMetadata,
            "DUOX ECC GetKeySettings returned an unexpected response type.");
    require(!settings.piccLevel,
            "DUOX ECC GetKeySettings incorrectly reports PICC level.");
    require(settings.eccPrivateKeys.size() == EXPECTED_ECC_METADATA_COUNT,
            "DUOX ECC metadata returned an unexpected number of entries : expected " +
                std::to_string(EXPECTED_ECC_METADATA_COUNT) + ", received " +
                std::to_string(settings.eccPrivateKeys.size()) + ".");

    const auto validate = [&settings](std::size_t index, std::uint8_t keyNo, logicalaccess::CurveID curve)
    {
        const auto &entry = settings.eccPrivateKeys[index];

        require(entry.keyNo == keyNo,
            "ECC metadata slot " + std::to_string(index) + " returned an unexpected key number.");
        require(entry.curveId == curve,
            "ECC metadata slot " + std::to_string(index) + " returned an unexpected CurveID.");
        require(entry.keyPolicy == DUOX_TEST_KEY_POLICY,
            "ECC metadata slot " + std::to_string(index) + " returned an unexpected KeyPolicy.");
        require(entry.writeAccess == DUOX_TEST_WRITE_ACCESS,
            "ECC metadata slot " + std::to_string(index) + " returned an unexpected WriteAccess.");
        require(entry.keyUsageCtrLimit == DUOX_TEST_KUC_LIMIT,
            "ECC metadata slot " + std::to_string(index) + " returned an unexpected KUC limit.");
        require(entry.keyUsageCtr == 0,
            "ECC metadata slot " + std::to_string(index) + " returned an unexpected KUC value.");
    };

    // Slot 0 : generated NIST P-256
    validate(0, TEST_ECC_KEY_SLOT_P256, logicalaccess::CurveID::NIST_P256);
    // Slot 1 : generated Brainpool P-256 R1
    validate(1, TEST_ECC_KEY_SLOT_BRAINPOOL, logicalaccess::CurveID::BRAINPOOL_P256R1);
    // Slot 2 : imported P-256
    validate(2, TEST_ECC_KEY_SLOT_IMPORT, logicalaccess::CurveID::NIST_P256);
    // Slot 3 : metadata update test key
    validate(3, TEST_ECC_KEY_SLOT_METADATA, logicalaccess::CurveID::NIST_P256);

    log::pass("DUOX ECC private key metadata retrieved and validated.");

    for (const auto &entry : settings.eccPrivateKeys)
    {
        log::info("ECC slot " + std::to_string(entry.keyNo) + " : CurveID=" +
                  std::to_string(static_cast<unsigned int>(entry.curveId)) + ", KeyPolicy=" + hexValue(entry.keyPolicy, 4) +
                  ", WriteAccess=" + hexValue(entry.writeAccess) + ", KUC limit=" +
                  std::to_string(entry.keyUsageCtrLimit) + ", KUC=" + std::to_string(entry.keyUsageCtr));
    }
}

// -------------------------------------------------------------------------
// TEST 10 - Get CA Root Key metadata
// -------------------------------------------------------------------------
void testCARootMetadata(DUOXTestContext &context)
{

    const auto settings = context.duox()->getKeySettings(GET_KEY_SETTINGS_CA_ROOT_KEY);

    require(settings.responseType == logicalaccess::DUOXKeySettingsOption::CARootKeyMetadata,
            "DUOX CA Root Key GetKeySettings returned an unexpected response type.");
    require(!settings.piccLevel,
            "CA Root Key GetKeySettings incorrectly reports PICC level.");
    require(settings.caRootKeys.size() == EXPECTED_CA_ROOT_METADATA_COUNT,
        "DUOX CA Root Key metadata returned an unexpected number of entries : expected " +
            std::to_string(EXPECTED_CA_ROOT_METADATA_COUNT) + ", received " +
            std::to_string(settings.caRootKeys.size()) + ".");

    const auto &entry = settings.caRootKeys.front();

    require(entry.keyNo == TEST_CA_ROOT_KEY_SLOT,
            "DUOX CA Root Key metadata returned an unexpected key number.");
    require(entry.curveId == logicalaccess::CurveID::NIST_P256,
            "DUOX CA Root Key metadata returned an unexpected CurveID.");
    require(entry.accessRights == DUOX_TEST_CA_ACCESS_RIGHTS,
            "DUOX CA Root Key metadata returned unexpected AccessRights.");
    require(entry.writeAccess == DUOX_TEST_CA_WRITE_ACCESS,
            "DUOX CA Root Key metadata returned unexpected WriteAccess.");
    require(entry.readAccess == DUOX_TEST_CA_READ_ACCESS,
            "DUOX CA Root Key metadata returned unexpected ReadAccess.");
    require(entry.crlFile == DUOX_TEST_CA_CRL_FILE,
            "DUOX CA Root Key metadata returned unexpected CRLFile.");
    require(entry.crlFileAid == DUOX_TEST_CA_CRL_FILE_AID,
            "DUOX CA Root Key metadata returned unexpected CRLFileAID.");

    // These two assertions specifically exercise the semantic rule implemented by
    // getKeySettings() : CRL disabled => CRLFile == 0 and CRLFileAID == 0
    require(entry.crlFile == 0x00,
            "DUOX CA Root Key metadata indicates an unexpected CRL file.");
    require(entry.crlFileAid == 0x000000,
            "DUOX CA Root Key metadata indicates an unexpected CRL file AID.");

    log::pass("DUOX CA Root Key metadata retrieved and validated.");
    log::field("CA Root Key slot", static_cast<unsigned int>(entry.keyNo));
    log::field("CurveID", static_cast<unsigned int>(entry.curveId));
    log::field("AccessRights", hexValue(entry.accessRights, 4));
    log::field("WriteAccess", hexValue(entry.writeAccess));
    log::field("ReadAccess", hexValue(entry.readAccess));
    log::field("CRLFile", hexValue(entry.crlFile));
    log::field("CRLFileAID", hexValue(entry.crlFileAid, 6));
}

// -------------------------------------------------------------------------
// TEST 11 - Cross-check CA Root Key metadata against ExportKey
// -------------------------------------------------------------------------
void testCARootMetadataExportConsistency(DUOXTestContext &context)
{

    const auto metadata = context.duox()->getKeySettings(GET_KEY_SETTINGS_CA_ROOT_KEY);
    const auto exported = context.duox()->exportKey(TEST_CA_ROOT_KEY_SLOT, DUOX_COMM_MODE);
    const auto it = std::find_if(metadata.caRootKeys.begin(), metadata.caRootKeys.end(),
                                 [](const auto &entry)
                                 { return entry.keyNo == TEST_CA_ROOT_KEY_SLOT; });

    require(it != metadata.caRootKeys.end(),
            "CA Root Key metadata does not contain the exported slot.");
    require(it->curveId == logicalaccess::CurveID::NIST_P256,
            "CA Root Key metadata and configuration disagree on CurveID.");
    require(exported.size() == EXPECTED_P256_PUBLIC_KEY_SIZE,
            "ExportKey returned an unexpected public key size.");
    require(exported[0] == 0x04,
            "ExportKey returned a non-uncompressed P-256 public key.");

    log::pass("CA Root Key metadata is consistent with ExportKey.");
}

// -------------------------------------------------------------------------
// TEST 12 - PICC-level GetKeySettings
// -------------------------------------------------------------------------
void testPiccKeySettings(DUOXTestContext &context)
{

    // This is a read-only operation
    // Selecting PICC level does not modify the card
    context.selectPicc();

    const auto settings = context.duox()->getKeySettings();

    // DUOX PICC level must contain exactly one AES key
    requireAESKeySettings(settings, 1, true);

    log::pass("PICC-level GetKeySettings validated successfully.");

    // Return to the dedicated test application immediately
    context.restoreTestAuthentication();
    // Selecting an application does not restore the previous EV2 session.
    // Re-authenticate explicitly before continuing with authenticated tests

    log::pass("Dedicated DUOX application reselected and EV2 authentication restored.");
}

// -------------------------------------------------------------------------
// TEST 13 - ChangeKey : replace a non-authenticated application key
// -------------------------------------------------------------------------
void testChangeKey(DUOXTestContext &context)
{

    constexpr std::uint8_t KEY_SET_NO = 0;
    constexpr std::uint8_t KEY_NO     = SAFE_CHANGE_KEY_NO;

    context.assertChangeKeyContext(KEY_NO);

    // ---------------------------------------------------------------------
    // New key for application key 1
    // ---------------------------------------------------------------------
    const auto key = makeTestAESKey(CHANGE_KEY_VALUE_A, 0x01);

    log::info("Changing ONLY application key " + std::to_string(static_cast<unsigned int>(KEY_NO)) + "...");

    // ---------------------------------------------------------------------
    // Change key 1 while authenticated with key 0
    // ---------------------------------------------------------------------
    context.duox()->changeKey(KEY_NO, key);

    log::pass("Non-authenticated application key changed successfully.");

    const auto crypto = context.crypto();

    // Authentication with key 0 must remain valid
    requireEV2TestAuthentication(context);

    log::pass("Existing EV2 authentication remains valid.");

    // ---------------------------------------------------------------------
    // Verify host-side key store
    // ---------------------------------------------------------------------
    const auto stored = crypto->getKey(KEY_SET_NO, KEY_NO);

    requireNonNull(stored, "ChangeKey test : host-side key store was not updated.");
    require(stored->getKeyType() == logicalaccess::DF_KEY_AES,
            "ChangeKey test : host-side key has wrong type.");
    require(stored->getKeyVersion() == 0x01,
            "ChangeKey test : host-side key has wrong version.");
    require(stored->getData() == key->getData(),
        "ChangeKey test : host-side key material does not match the replacement key.");

    log::pass("Host-side crypto key store updated correctly.");

    // ---------------------------------------------------------------------
    // Verify card-side key by authenticating with key 1
    //
    // This is important : previous checks only prove that LogicalAccess updated its local key store
    // ---------------------------------------------------------------------
    log::info("Authenticating with the newly changed key...");

    authenticateWithKey(context, KEY_NO, key);

    log::pass("Changed application key successfully authenticated.");

    // ---------------------------------------------------------------------
    // Restore the normal test authentication context : key 0.
    // ---------------------------------------------------------------------

    context.restoreTestAuthentication();

    log::pass("Authentication restored to application key 0.");
}

// -------------------------------------------------------------------------
// TEST 14 - ChangeKeyEV2: change application key 1 in keyset 0
// -------------------------------------------------------------------------
void testChangeKeyEV2(DUOXTestContext &context)
{

    constexpr std::uint8_t KEY_NO     = SAFE_CHANGE_KEY_NO;
    constexpr std::uint8_t KEY_SET_NO = 0;

    context.assertChangeKeyContext(KEY_NO);

    const auto key = makeTestAESKey(CHANGE_KEY_VALUE_B, 0x02);

    log::info("Changing ONLY application key " + std::to_string(static_cast<unsigned int>(KEY_NO)) + " in test keyset " + std::to_string(static_cast<unsigned int>(KEY_SET_NO)) + "...");

    context.duox()->changeKeyEV2(KEY_SET_NO, KEY_NO, key);

    log::pass("ChangeKeyEV2 command completed.");

    // -------------------------------------------------------------
    // Host-side verification
    // -------------------------------------------------------------

    const auto stored = context.crypto()->getKey(KEY_SET_NO, KEY_NO);

    requireNonNull(stored, "ChangeKeyEV2 test : host-side key store was not updated.");
    require(stored->getKeyType() == logicalaccess::DF_KEY_AES,
            "ChangeKeyEV2 test : stored key is not AES.");
    require(stored->getKeyVersion() == 0x02,
            "ChangeKeyEV2 test : stored key has unexpected version.");

    // -------------------------------------------------------------
    // CARD-SIDE verification
    // -------------------------------------------------------------

    log::info("Authenticating with key 1 after ChangeKeyEV2...");

    authenticateWithKey(context, KEY_NO, key);

    log::pass("ChangeKeyEV2 changed key authenticates successfully.");

    // -------------------------------------------------------------
    // Restore key-0 authentication.
    // -------------------------------------------------------------

    context.restoreTestAuthentication();

    log::pass("ChangeKeyEV2 test authentication restored.");
}

// -------------------------------------------------------------------------
// TEST 15 - ChangeKey / ChangeKeyEV2 interoperability sequence
// -------------------------------------------------------------------------
void testChangeKeyInteroperability(DUOXTestContext &context)
{

    constexpr std::uint8_t KEY_NO     = SAFE_CHANGE_KEY_NO;
    constexpr std::uint8_t KEY_SET_NO = 0;

    context.assertChangeKeyContext(KEY_NO);

    const auto keyA = makeTestAESKey(CHANGE_KEY_VALUE_A, 0x10);
    const auto keyB = makeTestAESKey(CHANGE_KEY_VALUE_B, 0x11);
    const auto keyC = makeTestAESKey(CHANGE_KEY_VALUE_C, 0x12);

    // -------------------------------------------------------------
    // Step 1: ChangeKey
    // -------------------------------------------------------------

    log::info("Step 1/3 : ChangeKey -> key A...");

    context.duox()->changeKey(KEY_NO, keyA);
    authenticateWithKey(context, KEY_NO, keyA);

    log::pass("ChangeKey -> key A.");

    // -------------------------------------------------------------
    // Return to key 0
    // -------------------------------------------------------------

    context.restoreTestAuthentication();

    // -------------------------------------------------------------
    // Step 2: ChangeKeyEV2
    // -------------------------------------------------------------

    log::info("Step 2/3 : ChangeKeyEV2 -> key B...");

    context.duox()->changeKeyEV2(KEY_SET_NO, KEY_NO, keyB);
    authenticateWithKey(context, KEY_NO, keyB);

    log::pass("ChangeKeyEV2 -> key B.");

    // -------------------------------------------------------------
    // Return to key 0
    // -------------------------------------------------------------

    context.restoreTestAuthentication();

    // -------------------------------------------------------------
    // Step 3: ChangeKey again
    // -------------------------------------------------------------

    log::info("Step 3/3 : ChangeKey -> key C...");

    context.duox()->changeKey(KEY_NO, keyC);
    authenticateWithKey(context, KEY_NO, keyC);

    log::pass("ChangeKey -> key C.");

    // -------------------------------------------------------------
    // IMPORTANT: restore key-0 authentication before anything else.
    // -------------------------------------------------------------

    context.restoreTestAuthentication();

    log::pass("ChangeKey / ChangeKeyEV2 interoperability verified.");
}

// -------------------------------------------------------------------------
// Transaction Management - invalid Reader ID must be rejected locally
// -------------------------------------------------------------------------
void testCommitReaderIDRejectsInvalidLength(DUOXTestContext &context)
{

    const ByteVector invalidReaderID{0x01, 0x02, 0x03};

    // The length is validated locally : nothing is sent to the card
    expectThrows<logicalaccess::LibLogicalAccessException>(
        [&context, &invalidReaderID]() { context.duox()->commitReaderID(invalidReaderID); },
        "CommitReaderID with a 3-byte Reader ID");

    log::pass("Invalid Reader ID rejected.");
}

// ==============================================
// Test runner
// ==============================================

void createTestApplication(DUOXTestContext &context)
{
    // PICC-level operation : required for CreateApplication/DeleteApplication
    // PICC authentication is required to create an application
    // Re-select and re-authenticate after erase before creating the test application
    context.authenticatePicc();


    context.requireApplicationAbsent(DUOX_TEST_APPLICATION_AID);

    log::traceOperation("Create test application " + formatAid(DUOX_TEST_APPLICATION_AID), [&context]()
                        { context.duox()->createApplication(DUOX_TEST_APPLICATION_AID, logicalaccess::KS_DEFAULT, 2,
                                                            logicalaccess::DF_KEY_AES); });

    log::ok("Dedicated DUOX test application created.");
}

} // namespace

/** \brief Runs the DUOX key management suite on the connected card : launch cleanup, test application creation, tests, final cleanup. */
int runDUOXManageKeyPairTests(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    DUOXTestContext context(chip);


    // Safety configuration (must exist for each set of test)
    printTestSafetyPolicy(context);

    // 1 - Prepare the card (launch cleanup)
    context.prepare();

    // -------------------------------------------------------------------------
    // TEST 1 - FreeMem immediately after card preparation
    // -------------------------------------------------------------------------
    log::info("Querying DUOX free NV memory before test application creation...");

    /*
     * FreeMem is a PICC-level command
     *
     * The card has just been prepared and no DUOX test application has been created yet
     * This gives us a useful baseline for the memory lifecycle tests
     */
    const auto freeMemory = context.duox()->freeMem();

    log::ok("FreeMem succeeded.");
    log::field("Free NV memory", std::to_string(freeMemory) + " bytes");

    // 2 - Create only the dedicated test application
    // From this point the test application is owned by this execution : deleted at the end, even on failure
    duoxtest::TestApplicationCleanup cleanup(context, {DUOX_TEST_APPLICATION_AID}, false);
    createTestApplication(context);
    cleanup.arm();

    // 3 - Select ONLY the dedicated application
    // 4 - Verify the actual LogicalAccess application context
    context.selectTestApplication();

    const auto crypto = context.crypto();

    log::info("Current AID after selection : " + formatAid(crypto->d_currentAid));

    log::ok("Correct DUOX test application selected.");

    // 5 - Authenticate ONLY to the test application
    context.authenticateTestApplication();

    log::ok("Application authentication succeeded.");

    // 6 - Verify AID again after authentication
    if (context.crypto()->d_currentAid != DUOX_TEST_APPLICATION_AID)
        throw TestFailure("SAFETY FAILURE : current AID changed after authentication.");

    log::ok("Authenticated context is still the dedicated DUOX test application.");

    // 7 - Only now run ManageKeyPair tests
    log::tagged("SAFETY", "All preconditions satisfied.");
    log::tagged("SAFETY", "ManageKeyPair tests may now modify ECC keys ONLY inside the dedicated application.");

    /*
     * ManageKeyPair tests intentionally use Full communication mode
     * The test application is dedicated to these operations and its ECC write access is configured accordingly
     *
     * Tests covering Plain and MAC communication modes should be added separately
     * rather than mixing communication-mode coverage into these functional tests
     */
    TestSuite suite("DUOX ManageKeyPair");

    // A failure may leave the card authentication state inconsistent : do not run the remaining tests
    suite.setStopOnFirstFailure(true);

    const auto add = [&suite, &context](const std::string &name, void (*test)(DUOXTestContext &))
    { suite.add(name, [&context, test]() { test(context); }); };

    // Transaction management
    add("CommitReaderID rejects invalid Reader ID length", testCommitReaderIDRejectsInvalidLength);

    // Authentication / ManageKeyPair
    add("Verify AuthenticateEV2NonFirst key store fallback", testAuthenticateEV2NonFirst);
    add("Generate NIST P-256 key pair", testGenerateP256);
    add("Generate Brainpool P-256 R1 key pair", testGenerateBrainpool);
    add("Import P-256 private key", testImportP256);
    add("Update ECC key metadata", testUpdateMetadata);

    // CA Root Key
    add("Create CA Root Key", testCreateCARootKey);
    add("Export ECC public key", testExportKey);

    // GetKeySettings
    add("Get DUOX application key settings", testApplicationKeySettings);
    add("Verify default GetKeySettings overload", testDefaultKeySettings);
    add("Get DUOX ECC private key metadata", testECCMetadata);
    add("Get DUOX CA Root Key metadata", testCARootMetadata);
    add("Cross-check CA Root Key metadata and ExportKey", testCARootMetadataExportConsistency);
    add("Get PICC-level DUOX key settings", testPiccKeySettings);

    // ChangeKey
    add("ChangeKey : replace a non-authenticated application key", testChangeKey);
    add("ChangeKeyEV2 end-to-end test", testChangeKeyEV2);
    add("ChangeKey <-> ChangeKeyEV2 interoperability", testChangeKeyInteroperability);

    const int result = suite.run();

    // Explicit cleanup so that its log appears before the end of the run (the destructor is the fallback)
    cleanup.cleanup();

    return result;
}

// ==============================================
// Main
// ==============================================

int main()
{
    /*
     * SAFETY RULES
     *
     * 1 - PICC selection is allowed ONLY for authentication required to create/delete DUOX_TEST_APPLICATION_AID
     * 2 - PICC Master Key is never modified.
     *     PICC Master Key authentication is allowed only for creation/deletion of DUOX_TEST_APPLICATION_AID
     * 3 - ChangeKey may modify only application key 1
     * 4 - Never call SetConfiguration()
     * 5 - Never call InitializeKeySet()
     * 6 - Never call RollKeySet()
     * 7 - ONLY create/delete DUOX_TEST_APPLICATION_AID
     * 8 - NEVER create or delete any other application
     * 9 - All ECC operations are restricted to DUOX_TEST_APPLICATION_AID
     * 10 - The dedicated test application is deleted after the tests
     */

    log::banner("DUOX MANAGEKEYPAIR TEST SUITE");

    try
    {
        if (CARD_PREPARATION_MODE == duoxtest::CardPreparationMode::EraseCard)
        {
            log::warn("CARD_PREPARATION_MODE = EraseCard");
            log::warn("ALL applications and files will be deleted (unless a protected application is present).");
        }
        else
        {
            log::info("CARD_PREPARATION_MODE = DeleteTestApplications");
            log::info("Only the dedicated test application may be deleted.");
        }

        CardSession session(cardReaderName());
        session.waitForCard();

        if (!duoxtest::isDUOXCard(session.chip()))
        {
            log::info("Card is not a DUOX card. Nothing will be modified.");
            return EXIT_SUCCESS;
        }

        log::info("Card is a DUOX card.");

        return runDUOXManageKeyPairTests(session.chip());
    }
    catch (const std::exception& exception) // NOSONAR - top-level handler : report any failure and exit cleanly
    {
        log::error(std::string("FATAL : ") + exception.what());
        return EXIT_FAILURE;
    }
    catch (...) // NOSONAR - top-level handler : report any failure and exit cleanly
    {
        log::error("FATAL : unknown exception.");
        return EXIT_FAILURE;
    }
}

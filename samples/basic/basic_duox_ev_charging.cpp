/**
 * \file basic_duox_ev_charging.cpp
 * \brief DUOX EV Charging integration test suite on a physical card.
 *
 * Test coverage :
 *
 * Factory EV Charging application :
 *  - Application discovery
 *  - ISO7816 application selection
 *  - Certificate retrieval
 *  - Certificate size validation
 *  - Certificate BER-TLV parsing
 *  - Certificate structural validation
 *  - Certificate UID binding
 *  - Certificate validity dates
 *  - Optional trusted CA signature verification
 *  - Additional data retrieval
 *  - BrainpoolP256r1 challenge signing
 *  - Dynamic signature verification
 *
 * Dedicated test application :
 *  - Application discovery
 *  - Application creation
 *  - ISO DF name configuration
 *  - Certificate and additional data file creation
 *  - BrainpoolP256r1 ECC key generation
 *  - EV Charging configuration placeholders
 *  - VDE_ReadData
 *  - VDE_ECDSASign
 *  - VDE_WriteData
 *  - Read-after-write verification
 *  - Optional irreversible file locking
 *
 * SAFETY :
 *  - The factory EV Charging application is never modified, deleted or erased (protected application) :
 *    when it is present, the full PICC erase is replaced by the deletion of the test application only
 *  - An existing test application is never overwritten
 *  - Only a test application created by this execution is eligible for automatic cleanup
 *  - The PICC Master Key and application AES keys are never changed
 *  - ECC private keys are generated on the card
 *  - No private key is imported or exported
 *  - The irreversible lock test is ENABLED by default (RUN_IRREVERSIBLE_LOCK_TEST) : it only locks files
 *    of the test application, which is deleted afterwards
 *
 * IMPORTANT :
 *  - Use a dedicated DUOX test card
 *  - Verify the PICC Master Key
 *  - Verify the default application AES key
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <logicalaccess/bufferhelper.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>

#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>
#include <logicalaccess/plugins/cards/duox/duoxcrypto.hpp>
#include <logicalaccess/plugins/cards/duox/duoxCertificateValidator.hpp>

#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>

#include <common/duox_test_card.hpp>
#include <common/test_reader.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>
#include <common/test_assert.hpp>

using namespace logicalaccess;
using namespace basic_test;

namespace
{

// ==============================================
// Configuration
// ==============================================

// Factory EV Charging application.
// The commonly displayed identifier is 0xF61010. 0x1010F6 in MSB first representation.
// Registered as a protected application in duox_test_card.cpp : never written, deleted or erased.
constexpr std::uint32_t EV_CHARGING_FACTORY_AID = 0x1010F6U;

// Dedicated application reserved for this sample
constexpr std::uint32_t EV_CHARGING_TEST_AID = 0x123456U;

using duoxtest::PICC_LEVEL_AID;

constexpr std::uint8_t APP_MASTER_KEY_NO  = 0x00U;
constexpr std::uint8_t ECC_KEY_NO         = 0x00U;

constexpr std::uint16_t ECC_KEY_POLICY_CRYPTO_REQUEST_SIGN = 0x0010U;
constexpr std::uint16_t ECC_KEY_POLICY = ECC_KEY_POLICY_CRYPTO_REQUEST_SIGN;
constexpr std::uint8_t ECC_KEY_WRITE_ACCESS = 0x0FU;

constexpr std::uint32_t ECC_KEY_USAGE_COUNTER_LIMIT = 0U;

constexpr std::size_t EV_CHARGING_CHALLENGE_SIZE  = 32U;
constexpr std::size_t EV_CHARGING_SIGNATURE_SIZE  = 64U;
constexpr std::size_t EV_CHARGING_PUBLIC_KEY_SIZE = 65U;

constexpr std::size_t CERTIFICATE_SIZE_UID7  = 193U;
constexpr std::size_t CERTIFICATE_SIZE_UID10 = 199U;
constexpr std::size_t CERTIFICATE_FILE_SIZE = CERTIFICATE_SIZE_UID10; // Maximum supported certificate size

constexpr std::size_t ADDITIONAL_DATA_FILE_SIZE = 1024U;

// Factory EV Charging application ISO DF name.
const ByteVector FACTORY_EV_CHARGING_DF_NAME(duox_ev_charging::protocol::APPLICATION_DF_NAME.begin(),
                                             duox_ev_charging::protocol::APPLICATION_DF_NAME.end());

// Dedicated test application ISO DF name.
// It is intentionally different from the factory application name
const ByteVector TEST_EV_CHARGING_DF_NAME = {0xA0U, 0x00U, 0x00U, 0x08U, 0x45U, 0x00U,
                                             0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
                                             0x00U, 0x12U, 0x34U, 0x56U};

constexpr std::uint16_t FACTORY_APPLICATION_ISO_FILE_ID = duox_ev_charging::protocol::APPLICATION_ISO_FILE_ID;
constexpr std::uint16_t TEST_APPLICATION_ISO_FILE_ID    = 0xDF01U;

constexpr std::uint16_t CERTIFICATE_ISO_FILE_ID     = duox_ev_charging::protocol::CERTIFICATE_ISO_FILE_ID;
constexpr std::uint16_t ADDITIONAL_DATA_ISO_FILE_ID = duox_ev_charging::protocol::ADDITIONAL_DATA_ISO_FILE_ID;

constexpr std::uint8_t CERTIFICATE_FILE_NO     = 0x00U;
constexpr std::uint8_t ADDITIONAL_DATA_FILE_NO = 0x01U;

// EraseCard : full PICC erase, automatically replaced by the deletion of the test application only
// when a protected application (factory EV Charging application) is present on the card
constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

// Test-application operations can be disabled
constexpr bool TEST_APPLICATION_VDE_CONFIGURED = true;

// Lock operation is irreversible.
constexpr bool RUN_IRREVERSIBLE_LOCK_TEST = true;

// Only applications created during this execution may be deleted.
constexpr bool DELETE_TEST_APPLICATION_AFTER_TESTS = true;

// Optional trusted CA public key.
// Supply the 65 byte uncompressed BrainpoolP256r1 public key.
// Leave empty to skip certificate authenticity verification.
const ByteVector TRUSTED_CA_PUBLIC_KEY = {};

// Test credentials
// PICC Master Key : duoxtest::DEFAULT_PICC_MASTER_KEY_NO / DEFAULT_PICC_MASTER_KEY_HEX (common/duox_test_card.hpp)
constexpr char TEST_APPLICATION_AUTH_KEY_HEX[] = "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

// ==============================================

static_assert(EV_CHARGING_FACTORY_AID != EV_CHARGING_TEST_AID, "The test application cannot use the factory application AID.");

// ==============================================
// Assertions
// ==============================================

// ==============================================
// Test keys
// ==============================================

std::shared_ptr<DESFireKey> createTestApplicationKey()
{
    return duoxtest::makeKey(TEST_APPLICATION_AUTH_KEY_HEX);
}

// ==============================================
// Challenge generation
// ==============================================

ByteVector generateChallenge()
{
    std::random_device randomDevice;

    ByteVector challenge(EV_CHARGING_CHALLENGE_SIZE);

    for (auto &byte : challenge)
        byte = static_cast<std::uint8_t>(randomDevice() & 0xFFU);

    return challenge;
}

ByteVector createTestPayload(std::size_t size)
{
    ByteVector payload;
    payload.reserve(size);

    for (std::size_t i = 0U; i < size; ++i)
        payload.push_back(static_cast<std::uint8_t>((i * 37U + 0xA5U) & 0xFFU));

    return payload;
}

// ==============================================
// DUOX test context
// ==============================================

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{"EV Charging test", EV_CHARGING_TEST_AID}};
    return configuration;
}

class DUOXTestContext : public duoxtest::DUOXTestCard
{
  public:
    explicit DUOXTestContext(const std::shared_ptr<Chip> &chip)
        : DUOXTestCard(chip, createCardConfiguration())
        , desfireCommands(desfire())
        , duoxCommands(duox())
        , iso7816Commands(duoxISO7816())
    {
    }

    void authenticateApplication()
    {
        DUOXTestCard::authenticateApplication(EV_CHARGING_TEST_AID, APP_MASTER_KEY_NO, createTestApplicationKey());
    }

    const std::shared_ptr<DESFireCommands> desfireCommands;
    const std::shared_ptr<DUOXCommands> duoxCommands;
    const std::shared_ptr<DUOXISO7816Commands> iso7816Commands;

    ByteVector cardUID;
};

void printTestSafetyPolicy(const DUOXTestContext &context)
{
    context.printSafetyPolicy({{"Factory application", "READ / SIGN ONLY"},
                               {"Existing test app", "NEVER OVERWRITTEN"},
                               {"Application keys", "NEVER CHANGED"},
                               {"Irreversible lock", RUN_IRREVERSIBLE_LOCK_TEST ? "ENABLED" : "DISABLED"}});
}

// ==============================================
// Card UID
// ==============================================

ByteVector getCardUID(DUOXTestContext &context)
{
    log::section("AUTHENTICATED CARD UID RETRIEVAL");

    requireNonNull(context.duoxCommands, "DUOX command interface is unavailable.");

    // GetCardUID is performed at PICC level
    context.authenticatePicc();

    ByteVector uid;

    log::traceOperation("Retrieve authenticated physical card UID",
                   [&context, &uid]() { uid = context.duoxCommands->getCardUID(); });

    require(uid.size() == 7U || uid.size() == 10U, "GetCardUID returned an unsupported UID length.");

    log::pass("Authenticated GetCardUID operation successful.");

    log::info("Card UID : " + toHex(uid));

    return uid;
}

// ==============================================
// Access Rights
// ==============================================

DESFireAccessRights createEVChargingFileAccessRights()
{
    DESFireAccessRights accessRights = {};

    accessRights.readAccess         = AR_FREE;
    accessRights.writeAccess        = AR_FREE;
    accessRights.readAndWriteAccess = AR_FREE;
    accessRights.changeAccess       = AR_FREE;

    return accessRights;
}

// ==============================================
// Application selection and discovery
// ==============================================

bool factoryApplicationExists(DUOXTestContext &context)
{
    const bool exists = context.applicationExists(EV_CHARGING_FACTORY_AID);

    if (exists)
    {
        log::pass("Factory EV Charging application found : " + formatAid(EV_CHARGING_FACTORY_AID));
    }
    else
    {
        log::skip("Factory EV Charging application not found.");
    }

    return exists;
}

bool testApplicationExists(DUOXTestContext &context)
{
    const bool exists = context.applicationExists(EV_CHARGING_TEST_AID);

    if (exists)
    {
        log::info("Dedicated test application already exists : " + formatAid(EV_CHARGING_TEST_AID));
    }
    else
    {
        log::info("Dedicated test application does not exist : " + formatAid(EV_CHARGING_TEST_AID));
    }

    return exists;
}

// ==============================================
// ISO7816 application selection
// ==============================================

ByteVector selectEVChargingApplication(DUOXTestContext &context, const ByteVector &dfName)
{
    require(!dfName.empty(), "Application DF name cannot be empty.");

    ByteVector response;

    log::traceOperation("ISO7816 SELECT FILE by DF name", [&context, &dfName, &response]()
                   { response = context.iso7816Commands->isoSelectFile(dfName); });

    return response;
}

void selectFactoryEVChargingApplication(DUOXTestContext &context)
{
    context.selectApplication(EV_CHARGING_FACTORY_AID);

    selectEVChargingApplication(context, FACTORY_EV_CHARGING_DF_NAME);

    log::pass("Factory EV Charging application selected.");
}

void selectTestEVChargingApplication(DUOXTestContext &context)
{
    selectEVChargingApplication(context, TEST_EV_CHARGING_DF_NAME);

    log::pass("Test EV Charging application selected.");
}

// ==============================================
// ==============================================
// Application file configuration
// ==============================================

void createCertificateFile(DUOXTestContext &context)
{
    const DESFireAccessRights accessRights = createEVChargingFileAccessRights();

    log::traceOperation("Create EV Charging certificate StandardDataFile",
                   [&context, &accessRights]()
                   {
                       context.iso7816Commands->createStdDataFile(
                           CERTIFICATE_FILE_NO, CM_ENCRYPT, accessRights,
                           CERTIFICATE_FILE_SIZE, CERTIFICATE_ISO_FILE_ID, false);
                   });
}

void createAdditionalDataFile(DUOXTestContext &context)
{
    const DESFireAccessRights accessRights = createEVChargingFileAccessRights();

    log::traceOperation("Create EV Charging additional data StandardDataFile",
                   [&context, &accessRights]()
                   {
                       context.iso7816Commands->createStdDataFile(
                           ADDITIONAL_DATA_FILE_NO, CM_ENCRYPT, accessRights,
                           ADDITIONAL_DATA_FILE_SIZE, ADDITIONAL_DATA_ISO_FILE_ID, false);
                   });
}

// ==============================================
// Test application provisioning
// ==============================================

void createTestApplication(DUOXTestContext &context)
{
    log::section("CREATE DEDICATED EV CHARGING TEST APPLICATION");

    require(!context.applicationExists(EV_CHARGING_TEST_AID), "Refusing to overwrite an existing test application.");

    context.authenticatePicc();

    log::traceOperation("Create dedicated EV Charging application",
                   [&context]()
                   {
                       context.duoxCommands->createApplication(
                           EV_CHARGING_TEST_AID, KS_DEFAULT, 1, DF_KEY_AES,
                           FidSupport::FIDS_ISO_FID, TEST_APPLICATION_ISO_FILE_ID,
                           TEST_EV_CHARGING_DF_NAME, 0, 0, 0, 0,
                           true,   // specificCapabilityData
                           false); // specificVCKeys
                   });

    require(context.applicationExists(EV_CHARGING_TEST_AID), "Test application creation could not be verified.");

    context.selectApplication(EV_CHARGING_TEST_AID);

    log::traceOperation("Authenticate with test application master key",
                   [&context]()
                   {
                       context.duoxCommands->authenticateEV2First(APP_MASTER_KEY_NO, createTestApplicationKey());
                   });

    createCertificateFile(context);
    createAdditionalDataFile(context);

    log::pass("Dedicated EV Charging test application provisioned.");

    log::info("Application AID : " + formatAid(EV_CHARGING_TEST_AID));
}

// ==============================================
// Test application discovery and file checks
// ==============================================

bool testApplicationHasRequiredFiles(DUOXTestContext &context)
{
    try
    {
        context.selectApplication(EV_CHARGING_TEST_AID);

        const auto files = context.desfireCommands->getFileIDs();
        const bool hasCertificateFile = std::find(files.begin(), files.end(), CERTIFICATE_FILE_NO) != files.end();
        const bool hasAdditionalDataFile = std::find(files.begin(), files.end(), ADDITIONAL_DATA_FILE_NO) != files.end();

        if (!hasCertificateFile)
            log::skip("Existing test application has no certificate file.");

        if (!hasAdditionalDataFile)
            log::skip("Existing test application has no additional data file.");

        return hasCertificateFile && hasAdditionalDataFile;
    }
    catch (const std::exception &exception) // NOSONAR - best-effort discovery : any failure means "files unavailable"
    {
        log::fail("Test application file discovery", exception.what());

        return false;
    }
}

// ==============================================
// Factory application discovery
// ==============================================

void discoverFactoryApplication(DUOXTestContext &context)
{
    log::section("FACTORY EV CHARGING APPLICATION DISCOVERY");

    if (!factoryApplicationExists(context))
    {
        log::skip("Factory EV Charging tests cannot run.");

        return;
    }

    context.selectApplication(EV_CHARGING_FACTORY_AID);
    selectFactoryEVChargingApplication(context);

    log::pass("Factory EV Charging application discovered and selected successfully.");

    log::info("Factory application will remain untouched.");
}

// ==============================================
// EV Charging certificate retrieval
// ==============================================

ByteVector readFactoryCertificate(DUOXTestContext &context)
{
    log::section("FACTORY CERTIFICATE RETRIEVAL");

    selectFactoryEVChargingApplication(context);

    ByteVector certificate;

    log::traceOperation("Read factory EV Charging certificate",
                   [&context, &certificate]()
                   {
                       certificate = context.duoxCommands->VDE_ReadData(duox_ev_charging::FileNo::Certificate);
                   });

    require(!certificate.empty(), "Factory certificate is empty.");

    log::info("Certificate size : " + std::to_string(certificate.size()) + " bytes.");
    log::info("Certificate data : " + toHex(certificate));

    return certificate;
}

// ==============================================
// Certificate size validation
// ==============================================

void testCertificateSize(const ByteVector &certificate)
{
    log::section("CERTIFICATE SIZE VALIDATION");

    require(certificate.size() == CERTIFICATE_SIZE_UID7 || certificate.size() == CERTIFICATE_SIZE_UID10,
            "Unexpected EV Charging certificate size. Expected 193 or 199 bytes.");

    if (certificate.size() == CERTIFICATE_SIZE_UID7)
    {
        log::pass("Certificate has the expected 193 byte UID7 format.");
    }
    else
    {
        log::pass("Certificate has the expected 199 byte UID10 format.");
    }
}

// ==============================================
// Certificate parsing
// ==============================================

EVChargingCertificate parseFactoryCertificate(const ByteVector &certificate)
{
    log::section("CERTIFICATE TLV PARSING");

    EVChargingCertificate parsedCertificate;

    log::traceOperation(
        "Parse EV Charging certificate", [&certificate, &parsedCertificate]()
        { parsedCertificate = DUOXCrypto::VDE_ParseCertificate(certificate); });

    log::pass("Certificate successfully parsed.");

    return parsedCertificate;
}

// ==============================================
// Certificate field diagnostics
// ==============================================

void printCertificateField(const std::string &name, const ByteVector &value)
{
    log::taggedField("CERTIFICATE", name, toHex(value));
}

void printCertificateInformation(const EVChargingCertificate &certificate)
{
    log::section("CERTIFICATE INFORMATION");

    printCertificateField("UID", certificate.uid);
    printCertificateField("CA identifier", certificate.caId);
    printCertificateField("Subject identifier", certificate.subjectIdentifier);
    printCertificateField("Key usage", certificate.keyUsage);
    printCertificateField("Effective date", certificate.effectiveDate);
    printCertificateField("Expiration date", certificate.expirationDate);

    log::taggedField("CERTIFICATE", "CA SD image number", static_cast<unsigned int>(certificate.caSecurityDomainImageNumber));

    printCertificateField("Public key data", certificate.publicKeyData);
    printCertificateField("Public key", certificate.publicKey);

    log::taggedField("CERTIFICATE", "Key parameter reference", static_cast<unsigned int>(certificate.keyParameterReference));

    printCertificateField("Signature", certificate.signature);

    log::info("Signed data size : " + std::to_string(certificate.signedData.size()) + " bytes.");
    log::info("Signed data : " + toHex(certificate.signedData));
}

// ==============================================
// Certificate structural validation
// ==============================================

void testCertificateStructure(const EVChargingCertificate &certificate)
{
    log::section("CERTIFICATE STRUCTURAL VALIDATION");

    log::traceOperation("Validate certificate mandatory fields", [&certificate]()
                   { DUOXCrypto::VDE_ValidateCertificate(certificate); });

    require(certificate.uid.size() == 7U || certificate.uid.size() == 10U, "Certificate UID has an unsupported size.");

    expectResponseSize(certificate.publicKey, EV_CHARGING_PUBLIC_KEY_SIZE, "Certificate public key");

    require(certificate.publicKey.front() == 0x04U, "Certificate public key is not uncompressed.");

    expectResponseSize(certificate.signature, EV_CHARGING_SIGNATURE_SIZE, "Certificate signature");

    require(!certificate.signedData.empty(), "Certificate signed data is empty.");
    require(!certificate.caId.empty(), "Certificate CA identifier is empty.");
    require(!certificate.subjectIdentifier.empty(), "Certificate subject identifier is empty.");
    require(!certificate.keyUsage.empty(), "Certificate key usage is empty.");

    log::pass("Certificate structure and mandatory fields are valid.");
}

// ==============================================
// Certificate UID binding
// ==============================================

void testCertificateUID(const EVChargingCertificate &certificate, const ByteVector &cardUID)
{
    log::section("CERTIFICATE UID BINDING");

    log::traceOperation("Verify certificate UID against physical card UID",
                   [&certificate, &cardUID]()
                   {
                       require(DUOXCrypto::VDE_VerifyCertificateUID(certificate, cardUID),
                               "Certificate UID does not match the card UID.");
                   });

    log::pass("Certificate UID matches the physical card UID.");

    // Negative test : a modified UID must not match.
    ByteVector invalidUID = cardUID;

    invalidUID.front() ^= 0x01U;

    require(!DUOXCrypto::VDE_VerifyCertificateUID(certificate, invalidUID),
            "Certificate UID verification accepted an incorrect UID.");

    log::pass("Negative UID verification correctly rejected a modified UID.");
}

// ==============================================
// Certificate validity dates
// ==============================================

void testCertificateValidityDates(const EVChargingCertificate &certificate)
{
    log::section("CERTIFICATE VALIDITY DATES");

    log::info("Certificate effective date : " + toHex(certificate.effectiveDate));
    log::info("Certificate expiration date : " + toHex(certificate.expirationDate));

    // The caller must supply a trustworthy current date.
    // This test uses the system clock only as a diagnostic reference; it is not a trusted time source
    const std::time_t now = std::time(nullptr);

    require(now != static_cast<std::time_t>(-1), "Unable to obtain system time.");

    std::tm currentTime = {};

#if defined(_WIN32)
    require(localtime_s(&currentTime, &now) == 0, "Unable to convert system time.");
#else
    require(localtime_r(&now, &currentTime) != nullptr, "Unable to convert system time.");
#endif

    const int year  = currentTime.tm_year + 1900;
    const int month = currentTime.tm_mon + 1;
    const int day   = currentTime.tm_mday;

    log::info("System date : " + std::to_string(year) + "-" + std::to_string(month) + "-" + std::to_string(day));

    // Date is the date representation used by the DUOX certificate validator in this codebase
    const EVChargingDate currentDate{static_cast<std::uint16_t>(year),
                                     static_cast<std::uint8_t>(month),
                                     static_cast<std::uint8_t>(day)};

    log::traceOperation("Verify certificate validity period",
                   [&certificate, &currentDate]()
                   {
                       require(
                           DUOXCrypto::VDE_IsCertificateValidAt(certificate, currentDate),
                           "Certificate is not currently valid.");
                   });

    log::pass("Certificate is within its validity period.");
}

// ==============================================
// Certificate authenticity
// ==============================================

void testCertificateAuthenticity(const ByteVector &rawCertificate, const EVChargingCertificate &certificate)
{
    log::section("CERTIFICATE AUTHENTICITY");

    if (TRUSTED_CA_PUBLIC_KEY.empty())
    {
        log::skip("No trusted CA public key configured. Certificate authenticity cannot be established.");

        return;
    }

    expectResponseSize(TRUSTED_CA_PUBLIC_KEY, EV_CHARGING_PUBLIC_KEY_SIZE, "Trusted CA public key");

    log::traceOperation("Validate trusted CA public key",
                   []() { DUOXCrypto::VDE_ValidatePublicKey(TRUSTED_CA_PUBLIC_KEY); });

    log::traceOperation(
        "Verify factory certificate signature",
        [&certificate]()
        {
            require(DUOXCrypto::VDE_VerifyCertificate(certificate, TRUSTED_CA_PUBLIC_KEY),
                    "Certificate signature verification failed.");
        });

    log::pass("Factory certificate signature verified.");

    // Verify the overload accepting the original raw certificate
    log::traceOperation("Verify raw factory certificate",
                   [&rawCertificate]()
                   {
                       require(DUOXCrypto::VDE_VerifyCertificate(rawCertificate, TRUSTED_CA_PUBLIC_KEY),
                               "Raw certificate signature verification failed.");
                   });

    log::pass("Raw certificate verification succeeded.");
}

// ==============================================
// Factory additional data retrieval
// ==============================================

ByteVector readFactoryAdditionalData(DUOXTestContext &context)
{
    log::section("FACTORY ADDITIONAL DATA RETRIEVAL");

    selectFactoryEVChargingApplication(context);

    ByteVector additionalData;

    log::traceOperation("Read factory additional data file",
                   [&context, &additionalData]()
                   {
                       additionalData = context.duoxCommands->VDE_ReadData(
                           duox_ev_charging::FileNo::AdditionalData);
                   });

    log::info("Additional data size : " + std::to_string(additionalData.size()) + " bytes.");
    log::info("Additional data : " + toHex(additionalData));

    require(additionalData.size() <= ADDITIONAL_DATA_FILE_SIZE, "Factory additional data exceeds supported file capacity.");

    log::pass("Factory additional data retrieved successfully.");

    return additionalData;
}

// ==============================================
// Challenge validation
// ==============================================

void testChallengeValidation()
{
    log::section("EV CHARGING CHALLENGE VALIDATION");

    const ByteVector validChallenge = generateChallenge();

    log::traceOperation("Validate 32 byte challenge", [&validChallenge]()
                   { DUOXCrypto::VDE_ValidateChallenge(validChallenge); });

    log::pass("Valid challenge accepted.");

    const ByteVector emptyChallenge;

    expectException([&emptyChallenge]()
                    { DUOXCrypto::VDE_ValidateChallenge(emptyChallenge); }, "Empty challenge");

    ByteVector shortChallenge(EV_CHARGING_CHALLENGE_SIZE - 1U, 0xAAU);

    expectException([&shortChallenge]()
                    { DUOXCrypto::VDE_ValidateChallenge(shortChallenge); }, "31 byte challenge");

    ByteVector longChallenge(EV_CHARGING_CHALLENGE_SIZE + 1U, 0xAAU);

    expectException([&longChallenge]()
                    { DUOXCrypto::VDE_ValidateChallenge(longChallenge); }, "33 byte challenge");
}

// ==============================================
// Signature validation
// ==============================================

void testSignatureValidation()
{
    log::section("EV CHARGING SIGNATURE VALIDATION");

    ByteVector validSignature(EV_CHARGING_SIGNATURE_SIZE, 0x01U);

    log::traceOperation("Validate 64 byte raw signature representation", [&validSignature]()
                   { DUOXCrypto::VDE_ValidateSignature(validSignature); });

    log::pass("Correctly sized raw signature accepted.");

    ByteVector shortSignature(EV_CHARGING_SIGNATURE_SIZE - 1U, 0x01U);

    expectException([&shortSignature]()
                    { DUOXCrypto::VDE_ValidateSignature(shortSignature); }, "63 byte signature");

    ByteVector longSignature(EV_CHARGING_SIGNATURE_SIZE + 1U, 0x01U);

    expectException([&longSignature]()
                    { DUOXCrypto::VDE_ValidateSignature(longSignature); }, "65 byte signature");
}

// ==============================================
// Public key validation
// ==============================================

void testPublicKeyValidation(const ByteVector &publicKey)
{
    log::section("BRAINPOOLP256R1 PUBLIC KEY VALIDATION");

    log::traceOperation("Validate certificate BrainpoolP256r1 public key", [&publicKey]()
                   { DUOXCrypto::VDE_ValidatePublicKey(publicKey); });

    log::pass("Certificate public key representation is valid.");

    ByteVector emptyKey;

    expectException([&emptyKey]() { DUOXCrypto::VDE_ValidatePublicKey(emptyKey); }, "Empty public key");

    ByteVector invalidPrefix = publicKey;

    invalidPrefix.front() = 0x02U;

    expectException([&invalidPrefix]() { DUOXCrypto::VDE_ValidatePublicKey(invalidPrefix); },
                    "Compressed public key representation");

    ByteVector invalidLength(EV_CHARGING_PUBLIC_KEY_SIZE - 1U, 0x01U);

    expectException([&invalidLength]() { DUOXCrypto::VDE_ValidatePublicKey(invalidLength); }, "Invalid public key length");
}

// ==============================================
// Factory ECDSA signing
// ==============================================

ByteVector signFactoryChallenge(DUOXTestContext &context, const ByteVector &challenge)
{
    log::section("FACTORY EV CHARGING ECDSA SIGNING");

    selectFactoryEVChargingApplication(context);

    ByteVector signature;

    log::traceOperation("Generate factory EV Charging ECDSA signature", [&context, &challenge, &signature]()
                   { signature = context.duoxCommands->VDE_ECDSASign(challenge); });

    expectResponseSize(signature, EV_CHARGING_SIGNATURE_SIZE, "Factory ECDSA signature");

    log::traceOperation("Validate generated ECDSA signature", [&signature]()
                   { DUOXCrypto::VDE_ValidateSignature(signature); });

    log::pass("Factory generated a valid-length raw ECDSA signature.");

    return signature;
}

// ==============================================
// Factory ECDSA signature verification
// ==============================================

void testFactoryECDSAVerification(const ByteVector &publicKey, const ByteVector &challenge, const ByteVector &signature)
{
    log::section("FACTORY ECDSA SIGNATURE VERIFICATION");

    log::traceOperation("Verify factory ECDSA signature",
                   [&publicKey, &challenge, &signature]()
                   {
                       require(DUOXCrypto::VDE_ECDSAVerify(publicKey, challenge, signature),
                           "Factory ECDSA signature verification failed.");
                   });

    log::pass("Factory ECDSA signature verified successfully.");

    // Negative test : changing the challenge must invalidate the signature
    ByteVector modifiedChallenge = challenge;

    modifiedChallenge.front() ^= 0x01U;

    log::traceOperation("Reject signature against modified challenge", [&publicKey, &modifiedChallenge, &signature]()
        {
            require(!DUOXCrypto::VDE_ECDSAVerify(publicKey, modifiedChallenge, signature),
                    "ECDSA signature unexpectedly verified against a modified challenge.");
        });

    log::pass("Modified challenge correctly rejected.");

    // Negative test : changing the signature must invalidate it
    ByteVector modifiedSignature = signature;

    modifiedSignature.back() ^= 0x01U;

    log::traceOperation("Reject modified ECDSA signature", [&publicKey, &challenge, &modifiedSignature]()
        {
            require(!DUOXCrypto::VDE_ECDSAVerify(publicKey, challenge, modifiedSignature),
                    "Modified ECDSA signature was accepted.");
        });

    log::pass("Modified signature correctly rejected.");
}

// ==============================================
// Complete factory EV Charging test sequence
// ==============================================

/** \brief Read-only tests of the factory EV Charging application : no write operation is ever sent to it. */
void runFactoryEVChargingTests(DUOXTestContext &context)
{
    log::section("FACTORY EV CHARGING TEST SUITE");

    if (!factoryApplicationExists(context))
    {
        log::skip("Factory EV Charging application unavailable. Skipping factory tests.");
        return;
    }

    // ------------------------------------------
    // Certificate retrieval and parsing
    // ------------------------------------------

    const ByteVector rawCertificate = readFactoryCertificate(context);

    testCertificateSize(rawCertificate);

    const EVChargingCertificate certificate = parseFactoryCertificate(rawCertificate);

    printCertificateInformation(certificate);

    testCertificateStructure(certificate);

    // ------------------------------------------
    // UID and certificate validity
    // ------------------------------------------

    testCertificateUID(certificate, context.cardUID);

    testCertificateValidityDates(certificate);

    // ------------------------------------------
    // Certificate authenticity
    // ------------------------------------------

    testCertificateAuthenticity(rawCertificate, certificate);

    // ------------------------------------------
    // Additional data
    // ------------------------------------------

    const ByteVector additionalData = readFactoryAdditionalData(context);

    (void)additionalData;

    // ------------------------------------------
    // Public key validation
    // ------------------------------------------

    testPublicKeyValidation(certificate.publicKey);

    // ------------------------------------------
    // Challenge validation
    // ------------------------------------------

    testChallengeValidation();

    // ------------------------------------------
    // Signature validation
    // ------------------------------------------

    testSignatureValidation();

    // ------------------------------------------
    // Dynamic ECDSA signing and verification
    // ------------------------------------------

    const ByteVector challenge = generateChallenge();
    const ByteVector signature = signFactoryChallenge(context, challenge);

    testFactoryECDSAVerification(certificate.publicKey, challenge, signature);

    log::pass("Factory EV Charging test suite completed.");
}

// ==============================================
// Dedicated test application preparation
// ==============================================

/**
 * \brief Creates the test application, or reuses an existing one that has the required files (never modified nor deleted).
 *
 * \return false when the test application cannot be used : the dependent tests are then skipped.
 */
bool prepareTestApplication(DUOXTestContext &context, duoxtest::TestApplicationCleanup &applicationGuard)
{
    log::section("DEDICATED TEST APPLICATION PREPARATION");

    if (testApplicationExists(context))
    {
        log::info("Existing test application detected.");

        if (!testApplicationHasRequiredFiles(context))
        {
            log::skip("Existing test application does not contain all required files.");
            log::skip("Existing application will NOT be deleted or modified automatically.");

            return false;
        }

        log::pass("Existing test application has the required files.");

        return false;
    }

    // This execution owns the application because it did not exist before creation
    createTestApplication(context);

    applicationGuard.arm();

    log::pass("Test application ownership successfully registered.");

    return true;
}

// ==============================================
// Test application authentication
// ==============================================

void selectAndAuthenticateTestApplication(DUOXTestContext &context)
{
    context.authenticateApplication();

    log::pass("Test application selected and authenticated.");
}

void authenticateTestApplication(DUOXTestContext &context)
{
    context.authenticateApplication();

    log::pass("Test application authentication successful.");
}

void unauthenticateTestApplication(DUOXTestContext &context)
{
    // Selecting PICC level terminates the current application session
    context.duoxCommands->selectApplication(PICC_LEVEL_AID);

    // Selecting the test application without authenticating leaves the card in an unauthenticated application session
    context.duoxCommands->selectApplication(EV_CHARGING_TEST_AID);

    log::pass("Test application selected without authentication.");
}

// ==============================================
// Test application ECC provisioning
// ==============================================

void provisionTestApplicationECC(DUOXTestContext &context)
{
    log::section("TEST APPLICATION ECC PROVISIONING");

    selectAndAuthenticateTestApplication(context);

    ByteVector generatedPublicKey;

    log::traceOperation("Generate BrainpoolP256r1 ECC private key",
                   [&context, &generatedPublicKey]()
                   {
                       generatedPublicKey = context.duoxCommands->manageKeyPair(
                           ECC_KEY_NO, DUOXManageKeyPairOption::GenerateKeyPair,
                           CurveID::BRAINPOOL_P256R1, ECC_KEY_POLICY,
                           ECC_KEY_WRITE_ACCESS, ECC_KEY_USAGE_COUNTER_LIMIT);
                   });

    DUOXCrypto::VDE_ValidatePublicKey(generatedPublicKey);

    log::pass("ECC key pair generation command completed.");

    log::info("Generated public key : " + toHex(generatedPublicKey));

    // ------------------------------------------
    // EV Charging configuration
    // ------------------------------------------

    // ------------------------------------------
    // EV Charging configuration: Secure Messaging
    // ------------------------------------------

    log::traceOperation("Enable EV Charging functionality",
                   [&context]()
                   {
                       duox::configuration::secure_messaging::Configuration smConfig;
                       smConfig.configB = 0x10;

                       duox::configuration::Payload payload;
                       payload.option = duox::configuration::option::SECURE_MESSAGING;
                       payload.data   = smConfig.serialize();

                       context.duoxCommands->setConfiguration(payload, false);
                   });

    // ------------------------------------------
    // EV Charging configuration: Crypto API
    // ------------------------------------------

    log::traceOperation("Enable unrestricted EV Charging ECDSA signing access",
                   [&context]()
                   {
                       duox::configuration::crypto_api::Configuration cryptoConfig;
                       cryptoConfig.support = duox::configuration::crypto_api::Support::ECDSA_SIGN;
                       cryptoConfig.commMode = CM_PLAIN;
                       cryptoConfig.accessCondition = 0x0E;

                       duox::configuration::Payload payload;
                       payload.option = duox::configuration::option::CRYPTO_API_MANAGEMENT;
                       payload.data = cryptoConfig.serialize();

                       context.duoxCommands->setConfiguration(payload, false);
                   });

    log::pass("EV Charging Secure Messaging configuration completed.");
    log::pass("EV Charging Crypto API configuration completed.");

    log::pass("ECC provisioning and EV Charging configuration completed.");
}

// ==============================================
// Test application certificate retrieval
// ==============================================

ByteVector readTestApplicationCertificate(DUOXTestContext &context)
{
    log::section("TEST APPLICATION CERTIFICATE RETRIEVAL");

    unauthenticateTestApplication(context);

    ByteVector certificate;

    log::traceOperation("Read test application certificate",
                   [&context, &certificate]()
                   {
                       certificate = context.duoxCommands->VDE_ReadData(duox_ev_charging::FileNo::Certificate);
                   });

    log::info("Test certificate size : " + std::to_string(certificate.size()));

    return certificate;
}

// ==============================================
// Test application additional data retrieval
// ==============================================

ByteVector readTestApplicationAdditionalData(DUOXTestContext &context)
{
    log::section("TEST APPLICATION ADDITIONAL DATA RETRIEVAL");

    unauthenticateTestApplication(context);

    ByteVector data;

    log::traceOperation("Read test application additional data file",
                   [&context, &data]()
                   {
                       data = context.duoxCommands->VDE_ReadData(duox_ev_charging::FileNo::AdditionalData);
                   });

    log::info("Test additional data size : " + std::to_string(data.size()));

    return data;
}

// ==============================================
// Test application ECDSA signing
// ==============================================

ByteVector signTestApplicationChallenge(DUOXTestContext &context, const ByteVector &challenge)
{
    log::section("TEST APPLICATION ECDSA SIGNING");

    unauthenticateTestApplication(context);

    ByteVector signature;

    log::traceOperation("Generate test application ECDSA signature",
                   [&context, &challenge, &signature]()
                   { signature = context.duoxCommands->VDE_ECDSASign(challenge); });

    expectResponseSize(signature, EV_CHARGING_SIGNATURE_SIZE, "Test application ECDSA signature");

    DUOXCrypto::VDE_ValidateSignature(signature);

    log::pass("Test application generated a 64 byte ECDSA signature.");

    return signature;
}

// ==============================================
// Test application data writing
// ==============================================

void testAdditionalDataWriting(DUOXTestContext &context)
{
    log::section("TEST APPLICATION ADDITIONAL DATA WRITING");

    require(TEST_APPLICATION_VDE_CONFIGURED, "Test application EV Charging configuration is disabled.");

    unauthenticateTestApplication(context);

    const ByteVector payload = createTestPayload(128U);

    log::info("Payload size : " + std::to_string(payload.size()));
    log::info("Payload : " + toHex(payload));

    log::traceOperation("Write additional data payload", [&context, &payload]()
                   { context.duoxCommands->VDE_WriteData(payload); });

    log::pass("Additional data write operation completed.");

    // Read-after-write verification
    const ByteVector readBack = readTestApplicationAdditionalData(context);

    require(readBack.size() >= payload.size(),
            "Read-back data is smaller than the written payload.");

    require(std::equal(payload.begin(), payload.end(), readBack.begin()),
            "Read-back data does not match the written payload.");

    log::pass("Additional data read-after-write verification succeeded.");
}

// ==============================================
// Test application locking
// ==============================================

void testAdditionalDataLocking(DUOXTestContext &context)
{
    log::section("TEST APPLICATION ADDITIONAL DATA LOCKING");

    if (!RUN_IRREVERSIBLE_LOCK_TEST)
    {
        log::skip("Irreversible lock test disabled.");

        return;
    }

    require(TEST_APPLICATION_VDE_CONFIGURED, "Cannot lock an unconfigured test application.");

    log::info("WARNING : The following operation is irreversible.");
    log::info("Further writes to the additional data file may be permanently prevented.");

    unauthenticateTestApplication(context);

    log::traceOperation("Lock test application additional data file", [&context]() { context.duoxCommands->VDE_LockData(); });

    log::pass("Additional data lock command completed.");

    // Verify that a subsequent write is rejected
    const ByteVector rejectedPayload = createTestPayload(16U);

    bool writeRejected = false;

    try
    {
        context.duoxCommands->VDE_WriteData(rejectedPayload);
    }
    catch (const LibLogicalAccessException &exception) // CardException : status word returned by the card
    {
        writeRejected = true;

        log::info("Write after lock rejected : " + std::string(exception.what()));
    }

    require(writeRejected, "Card accepted a write after the file was locked.");

    log::pass("Write after lock correctly rejected.");
}

// ==============================================
// Test application read-only tests
// ==============================================

void runTestApplicationReadOnlyTests(DUOXTestContext &context)
{
    log::section("TEST APPLICATION READ-ONLY TESTS");

    const ByteVector certificate = readTestApplicationCertificate(context);

    log::info("Certificate currently contains " + std::to_string(certificate.size()) + " bytes.");

    const ByteVector additionalData = readTestApplicationAdditionalData(context);

    log::info("Additional data file currently contains " + std::to_string(additionalData.size()) + " bytes.");

    log::pass("Test application read-only operations completed.");
}

// ==============================================
// Complete test application test sequence
// ==============================================

/** \brief Provisioning, VDE read / sign / write and optional irreversible lock tests on the test application. */
void runTestApplicationTests(DUOXTestContext &context, duoxtest::TestApplicationCleanup &applicationGuard)
{
    log::section("DEDICATED TEST APPLICATION TEST SUITE");

    const bool newlyCreated = prepareTestApplication(context, applicationGuard);

    if (!newlyCreated && !applicationGuard.armed())
    {
        log::skip("Test application was not created by this execution.");
        log::skip("No provisioning, writing or locking will be performed.");

        runTestApplicationReadOnlyTests(context);

        return;
    }

    // ------------------------------------------
    // ECC key generation
    // ------------------------------------------

    provisionTestApplicationECC(context);

    // ------------------------------------------
    // Read-only tests
    // ------------------------------------------

    runTestApplicationReadOnlyTests(context);

    const ByteVector challenge = generateChallenge();
    const ByteVector signature = signTestApplicationChallenge(context, challenge);

    (void)signature;

    testAdditionalDataWriting(context);

    // ------------------------------------------
    // Irreversible operation
    // ------------------------------------------

    testAdditionalDataLocking(context);
}

// ==============================================
// ==============================================
// Complete DUOX EV Charging execution
// ==============================================

/** \brief Runs the factory (read-only) and dedicated test application EV Charging suites. */
int runDUOXEVChargingTests(DUOXTestContext &context)
{
    printTestSafetyPolicy(context);

    // Launch cleanup : the factory application is never erased (protected application)
    context.prepare();

    // Owns the test application only when this execution creates it (armed by prepareTestApplication)
    duoxtest::TestApplicationCleanup applicationGuard(context, {EV_CHARGING_TEST_AID}, false);

    TestSuite suite("DUOX EV CHARGING");

    // Tests share the card session state
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.afterAll = [&applicationGuard]()
    {
        // When disabled, the guard destructor still deletes an application created by this execution
        if (DELETE_TEST_APPLICATION_AFTER_TESTS)
            applicationGuard.cleanup();
    };
    suite.setHooks(hooks);

    suite.add("Read physical card UID", [&context]() { context.cardUID = getCardUID(context); });

    if (context.applicationExists(EV_CHARGING_FACTORY_AID))
        suite.add("Factory EV Charging application tests", [&context]() { runFactoryEVChargingTests(context); });
    else
        suite.addSkipped("Factory EV Charging application tests", "factory application does not exist");

    suite.add("Dedicated EV Charging test application tests",
              [&context, &applicationGuard]() { runTestApplicationTests(context, applicationGuard); });

    return suite.run();
}

} // anonymous namespace

// ==============================================
// Main
// ==============================================

int main()
{
    log::banner("LIBLOGICALACCESS DUOX EV CHARGING TEST SUITE");

    try
    {
        log::field("Test application", formatAid(EV_CHARGING_TEST_AID));
        log::field("Factory application", formatAid(EV_CHARGING_FACTORY_AID));
        log::field("Preparation mode",
                   CARD_PREPARATION_MODE == duoxtest::CardPreparationMode::EraseCard ? "EraseCard" : "DeleteTestApplications");
        log::field("Irreversible locking", RUN_IRREVERSIBLE_LOCK_TEST);

        CardSession session(cardReaderName());
        session.waitForCard();

        if (!duoxtest::isDUOXCard(session.chip()))
        {
            log::info("Card is not a DUOX card. Nothing will be modified.");
            return EXIT_SUCCESS;
        }

        log::ok("DUOX card successfully detected.");

        DUOXTestContext context(session.chip());

        return runDUOXEVChargingTests(context);
    }
    catch (const std::exception &exception) // NOSONAR - top-level handler : report any failure and exit cleanly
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

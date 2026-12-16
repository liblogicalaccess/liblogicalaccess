/**
 * \file basic_duox_transaction_management.cpp
 * \brief Real card DUOX transaction management integration tests.
 *
 * Tests :
 *  - Creation and deletion of an isolated DESFire application
 *  - Standard data file read/write
 *  - Backup file commit and abort
 *  - Value file credit/debit and transaction commit
 *  - LinearRecord file write/read and commit
 *  - Transaction MAC file configuration and TMAC verification
 *
 * SAFETY :
 *  - The PICC is erased only when no protected (pre-provisioned) application is present
 *  - Only the dedicated test application is eligible for cleanup
 *  - The PICC Master Key and application keys are never changed
 *  - An ambiguous commit is never retried automatically
 *
 * IMPORTANT:
 *  - Use a dedicated test card
 *  - Confirm the PICC AES key matches the card
 *  - Confirm the selected AID is reserved for this test
 */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <logicalaccess/bufferhelper.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>
#include <logicalaccess/plugins/cards/desfire/transactionmaccrypto.hpp>

#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>

#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/params.h>

#include <common/duox_test_card.hpp>
#include <common/test_reader.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>
#include <common/test_assert.hpp>
#include <common/transaction_test_cases.hpp>

using namespace logicalaccess;
using namespace basic_test;
using namespace basic_test::transactiontest;

namespace
{

// ==============================================
// (OpenSSL) Transaction Signature verification
// ==============================================

using EVPKeyPtr        = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using EVPKeyContextPtr = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;

EVPKeyPtr decodeDUOXPublicKey(const ByteVector &encodedPublicKey)
{
    constexpr std::size_t P256_COORDINATE_SIZE = 32U;
    constexpr std::size_t P256_POINT_SIZE      = 1U + 2U * P256_COORDINATE_SIZE;

    constexpr std::uint8_t ECC_UNCOMPRESSED_POINT_PREFIX = 0x04;

    EXCEPTION_ASSERT_WITH_LOG(encodedPublicKey.size() == P256_POINT_SIZE,
        LibLogicalAccessException, "DUOX NIST P-256 public key must be exactly 65 bytes.");

    EXCEPTION_ASSERT_WITH_LOG(encodedPublicKey.front() == ECC_UNCOMPRESSED_POINT_PREFIX,
        LibLogicalAccessException, "DUOX public key must use the uncompressed EC point format.");

    EVP_PKEY_CTX *rawContext = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);

    EXCEPTION_ASSERT_WITH_LOG(rawContext != nullptr,
        LibLogicalAccessException, "Failed to create OpenSSL EC public key import context.");

    EVPKeyContextPtr context(rawContext, &EVP_PKEY_CTX_free);

    EXCEPTION_ASSERT_WITH_LOG(EVP_PKEY_fromdata_init(context.get()) > 0,
        LibLogicalAccessException, "Failed to initialize OpenSSL EC public key import.");

    char groupName[] = "prime256v1";

    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, groupName, 0),

        // OSSL_PARAM takes a non-const pointer, but EVP_PKEY_fromdata only reads it
        OSSL_PARAM_construct_octet_string(
            OSSL_PKEY_PARAM_PUB_KEY, const_cast<std::uint8_t *>(encodedPublicKey.data()), // NOSONAR - read-only OpenSSL input
            encodedPublicKey.size()),

        OSSL_PARAM_construct_end()};

    EVP_PKEY *rawKey = nullptr;

    EXCEPTION_ASSERT_WITH_LOG(EVP_PKEY_fromdata(context.get(), &rawKey, EVP_PKEY_PUBLIC_KEY, params) > 0,
        LibLogicalAccessException, "Failed to import DUOX NIST P-256 public key.");

    EVPKeyPtr key(rawKey, &EVP_PKEY_free);

    EVP_PKEY_CTX *rawCheckContext = EVP_PKEY_CTX_new(key.get(), nullptr);

    EXCEPTION_ASSERT_WITH_LOG(rawCheckContext != nullptr,
        LibLogicalAccessException, "Failed to create EC public key validation context.");

    EVPKeyContextPtr checkContext(rawCheckContext, &EVP_PKEY_CTX_free);

    EXCEPTION_ASSERT_WITH_LOG(EVP_PKEY_public_check(checkContext.get()) > 0,
        LibLogicalAccessException, "DUOX NIST P-256 public key failed validation.");

    return key;
}

// ==============================================
// Configuration
// ==============================================

enum class TransactionMACReaderIDPolicy
{
    Required,
    NotRequired
};

using TestApplicationConfig = TransactionTestApplication;

// EraseCard : full PICC erase (refused when a protected application is present)
// Change to DeleteTestApplications to preserve unrelated card applications
constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

// Select the behavior of the TMAC file being created.
constexpr TransactionMACReaderIDPolicy TMAC_READER_ID_POLICY = TransactionMACReaderIDPolicy::Required;

// Reserve this AID exclusively for this test
constexpr std::uint32_t AES128_TEST_APPLICATION_AID = 0x123456;
constexpr std::uint32_t AES256_TEST_APPLICATION_AID = 0x123457;
constexpr std::uint32_t TSV_TEST_APPLICATION_AID    = 0x123458;
constexpr std::uint32_t EXCLUSION_TEST_APPLICATION_AID = 0x123459;

// Application layout (file numbers, sizes, communication mode) : common/transaction_test_cases.hpp

constexpr bool readerIDRequired()
{
    return TMAC_READER_ID_POLICY == TransactionMACReaderIDPolicy::Required;
}

// Test keys must match the keys provisioned on the dedicated test card
constexpr char TEST_AES128_AUTH_KEY_HEX[] =
    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

constexpr char TEST_AES256_AUTH_KEY_HEX[] =
    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 "
    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

constexpr char TEST_AES128_TMAC_KEY_HEX[] =
    "10 11 12 13 14 15 16 17 18 19 1A 1B 1C 1D 1E 1F";

constexpr char TEST_AES256_TMAC_KEY_HEX[] =
    "00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F "
    "10 11 12 13 14 15 16 17 18 19 1A 1B 1C 1D 1E 1F";


constexpr TestApplicationConfig AES128_TEST_CONFIG{"AES-128", AES128_TEST_APPLICATION_AID,
                                                   DF_KEY_AES, TEST_AES128_AUTH_KEY_HEX,
                                                   TEST_AES128_TMAC_KEY_HEX, readerIDRequired()};

constexpr TestApplicationConfig AES256_TEST_CONFIG{"AES-256", AES256_TEST_APPLICATION_AID,
                                                   DF_KEY_AES256, TEST_AES256_AUTH_KEY_HEX,
                                                   TEST_AES256_TMAC_KEY_HEX, readerIDRequired()};

constexpr TestApplicationConfig TSV_TEST_CONFIG{"TSV", TSV_TEST_APPLICATION_AID,
                                                DF_KEY_AES, TEST_AES128_AUTH_KEY_HEX,
                                                TEST_AES128_TMAC_KEY_HEX, false};

// Transaction MAC application whose Transaction MAC file excludes the standard data file from the TMI
constexpr TestApplicationConfig EXCLUSION_TEST_CONFIG{"AES-128 / TMI exclusion", EXCLUSION_TEST_APPLICATION_AID,
                                                      DF_KEY_AES, TEST_AES128_AUTH_KEY_HEX,
                                                      TEST_AES128_TMAC_KEY_HEX, false};
constexpr std::uint32_t EXCLUSION_FILE_MAP = 1U << DATA_FILE_NO;


// ECC configuration
constexpr std::uint8_t TSV_ECC_KEY_NO        = 0;
constexpr std::uint32_t DUOX_TEST_KUC_LIMIT  = 0;      // No key-usage limit
constexpr std::uint16_t DUOX_TEST_KEY_POLICY = 0x0040; // Enables ECC-based Transaction Signature

constexpr auto DUOX_COMM_MODE = logicalaccess::CM_ENCRYPT;

constexpr std::uint8_t DUOX_TEST_WRITE_AR  = 0x0E; // Free access
constexpr std::uint8_t DUOX_COMM_MODE_BITS = static_cast<std::uint8_t>(DUOX_COMM_MODE) << 4;
constexpr std::uint8_t DUOX_TEST_WRITE_ACCESS = DUOX_TEST_WRITE_AR | DUOX_COMM_MODE_BITS; // Free access

// ==============================================
// DUOX test context
// ==============================================

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{AES128_TEST_CONFIG.name, AES128_TEST_CONFIG.aid},
                                      {AES256_TEST_CONFIG.name, AES256_TEST_CONFIG.aid},
                                      {TSV_TEST_CONFIG.name, TSV_TEST_CONFIG.aid},
                                      {EXCLUSION_TEST_CONFIG.name, EXCLUSION_TEST_CONFIG.aid}};
    // PICC Master Key : shared default of DUOXCardConfiguration (common/duox_test_card.hpp)
    return configuration;
}

class DUOXTestContext : public duoxtest::DUOXTestCard
{
  public:
    explicit DUOXTestContext(const std::shared_ptr<Chip> &chip)
        : DUOXTestCard(chip, createCardConfiguration())
    {
    }

    void authenticateApplication(const TestApplicationConfig &config)
    {
        DUOXTestCard::authenticateApplication(config.aid, APP_KEY_NO, createApplicationAuthKey(config));
    }
};

void createTestApplication(DUOXTestContext &context, const TestApplicationConfig &config)
{
    context.authenticatePicc();

    // Only the application currently being created must be absent
    context.requireApplicationAbsent(config.aid);

    log::traceOperation(std::string("Create ") + config.name + " test application " + formatAid(config.aid),
                        [&config, &context]() { context.duox()->createApplication(config.aid, KS_DEFAULT, 1, config.keyType); });

    require(context.applicationExists(config.aid),
            std::string("Application creation could not be verified : ") + formatAid(config.aid));

    log::ok(std::string(config.name) + " test application created.");
}

void printTestSafetyPolicy(const DUOXTestContext &context)
{
    context.printSafetyPolicy({{"Application keys", "NEVER CHANGED"},
                               {"Ambiguous commit", "NEVER RETRIED"},
                               {"Reader ID policy", readerIDRequired() ? "REQUIRED" : "NOT REQUIRED"}});
}

// ==============================================
// Transaction Signature provisioning
// ==============================================

ByteVector provisionTSVECCKey(DUOXTestContext &context)
{
    ByteVector publicKey;

    log::traceOperation("Generate TSV NIST P-256 key pair",
                   [&context, &publicKey]()
                   {
                       publicKey = context.duox()->manageKeyPair(
                           TSV_ECC_KEY_NO, DUOXManageKeyPairOption::GenerateKeyPair,
                           CurveID::NIST_P256, DUOX_TEST_KEY_POLICY,
                           DUOX_TEST_WRITE_ACCESS, DUOX_TEST_KUC_LIMIT);
                   });

    require(!publicKey.empty(), "DUOX NIST P-256 generation returned an empty public key.");

    log::info("Generated public key (" + std::to_string(publicKey.size()) + " bytes) : " + toHex(publicKey));

    return publicKey;
}

void createTransactionSignatureFile(DUOXISO7816Commands &commands, const TestApplicationConfig &config)
{
    DUOXTransactionMACFileOptions options;

    options.fileNo            = TMAC_FILE_NO;
    options.communicationMode = EncryptionMode::CM_ENCRYPT;
    options.accessRights = DESFireAccessRights{AR_FREE, AR_NEVER, AR_NEVER, AR_FREE};
    // Can use createTestTransactionMACFileRights() for accessRights but our test on TSV doesn't use commitReaderID

    options.mode                      = DUOXTransactionMACFileMode::TransactionSignature;
    options.transactionSignatureKeyNo = 0;

    options.excludeFilesFromTMI = false;
    options.tmiExclusionFileMap = 0;

    const auto key = createTransactionMACKey(config);
    options.transactionMACKey = key;

    log::traceOperation(std::string("Create (") + config.name + ") TSV transaction signature file", [&commands, &options]()
        {
            commands.createTransactionMACFile(options);
        });
}

void provisionTSVFiles(DUOXISO7816Commands &commands, const TestApplicationConfig &config)
{
    createTransactionSignatureFile(commands, config);
    createDataFile(commands, DATA_FILE_NO);
}

void testTSVCommit(DUOXISO7816Commands &commands, EVP_PKEY *applicationPublicKey)
{
    log::section("TEST : TSV WRITE AND COMMIT");

    log::traceOperation("Initialize TSV transaction tracking", [&commands]() { commands.configureTransactionSignature(TMAC_FILE_NO); });

    const ByteVector payload{0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x33, 0x44};

    writeDataTraced(commands, DATA_FILE_NO, payload, "Write TSV test payload");

    // Check that the host-side TMI was actually populated
    const auto tmiBeforeCommit = commands.getTransactionMACInput();

    require(!tmiBeforeCommit.empty(), "TSV : no TMI was generated before CommitTransaction.");

    log::info("TSV TMI before commit : " + toHex(tmiBeforeCommit));

    const auto result = commitTraced(commands, true, "Commit TSV transaction");

    require(result.type == CommitTransactionResult::Type::Signature, "CommitTransaction did not return a TSV.");

    log::info("TMC : " + std::to_string(commands.decodeTransactionResultCounter(result)));

    // The 64-byte signature generated by the card
    log::info("Card TSV (" + std::to_string(result.signature.tsv.size()) + " bytes) : " +
            toHex(ByteVector(result.signature.tsv.begin(), result.signature.tsv.end())));

    require(result.signature.tsv.size() == 64U, "Transaction signature has an invalid size.");

    log::traceOperation("Verify transaction signature", [&applicationPublicKey, &commands, &result]()
        {
            const bool valid = commands.verifyTransactionSignature(result.signature, applicationPublicKey);
            log::info(std::string("Backend TSV verification : ") + (valid ? "VALID" : "INVALID"));
            require(valid, "Transaction Signature verification failed.");
        });

    auto tampered = result.signature;
    tampered.tsv[0] ^= 0x01U;

    log::traceOperation("Reject tampered transaction signature", [&applicationPublicKey, &commands, &tampered]()
        {
            require(!commands.verifyTransactionSignature(tampered, applicationPublicKey),
                    "TSV verification accepted a modified signature.");
        });

    // The AES applications configured a Transaction MAC on the same commands object : TSV must have dropped it
    log::traceOperation("Reject Transaction MAC verification in a TSV application", [&commands, &result]()
        {
            bool rejected = false;
            try
            {
                TransactionMACFileData unrelated{};
                unrelated.tmc = result.signature.tmc;
                (void)commands.verifyTransactionMAC(unrelated);
            }
            catch (const LibLogicalAccessException &)
            {
                rejected = true;
            }
            require(rejected, "A Transaction MAC key of another application is still usable after TSV configuration.");
        });

    log::pass("TSV verification and tamper detection.");
}

// ==============================================
// More Transaction Signature scenarios
// ==============================================

/** \brief Commits, requires a TSV and verifies it (and that a tampered copy is rejected). Returns the TMC. */
std::uint32_t commitAndVerifyTSV(DUOXISO7816Commands &commands, EVP_PKEY *applicationPublicKey, const std::string &description)
{
    require(!commands.getTransactionMACInput().empty(), description + " : expected a non-empty TMI before commit.");

    const auto result = commitTraced(commands, true, description);
    require(result.type == CommitTransactionResult::Type::Signature, description + " : CommitTransaction did not return a TSV.");
    require(commands.verifyTransactionSignature(result.signature, applicationPublicKey),
            description + " : TSV does not match the host side TMI.");

    auto tampered = result.signature;
    tampered.tsv[63] ^= 0x01U;
    require(!commands.verifyTransactionSignature(tampered, applicationPublicKey), description + " : tampered TSV accepted.");

    const auto tmc = commands.decodeTransactionResultCounter(result);
    log::info(description + " : TMC " + std::to_string(tmc));
    return tmc;
}

void testTSVReadOnly(DUOXISO7816Commands &commands, EVP_PKEY *applicationPublicKey)
{
    log::section("TEST : TSV READ-ONLY TRANSACTION");

    commands.configureTransactionSignature(TMAC_FILE_NO);

    // No backup file change : the non-empty TMI alone allows the commit
    const ByteVector expected{0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x33, 0x44};
    requireEqual(readDataTraced(commands, DATA_FILE_NO, expected, "Read TSV payload"), expected, "TSV payload mismatch.");
    (void)commitAndVerifyTSV(commands, applicationPublicKey, "Commit read-only TSV transaction");

    log::pass("TSV verified for a read-only transaction.");
}

void testTSVMultipleCommands(DUOXISO7816Commands &commands, EVP_PKEY *applicationPublicKey)
{
    log::section("TEST : TSV WITH MULTIPLE COMMANDS");

    commands.configureTransactionSignature(TMAC_FILE_NO);

    const ByteVector first{0x01, 0x02, 0x03, 0x04};
    const ByteVector second{0x05, 0x06, 0x07, 0x08, 0x09, 0x0A};
    writeDataTraced(commands, DATA_FILE_NO, first, "Write first payload");
    requireEqual(readDataTraced(commands, DATA_FILE_NO, first, "Read first payload"), first, "Read back mismatch.");
    writeDataTraced(commands, DATA_FILE_NO, second, "Write second payload");
    requireEqual(readDataTraced(commands, DATA_FILE_NO, second, "Read second payload"), second, "Read back mismatch.");
    const auto firstTMC = commitAndVerifyTSV(commands, applicationPublicKey, "Commit multi-command TSV transaction");

    // Consecutive transactions : new counter, new signature
    writeDataTraced(commands, DATA_FILE_NO, first, "Write in the next transaction");
    const auto secondTMC = commitAndVerifyTSV(commands, applicationPublicKey, "Commit next TSV transaction");
    require(secondTMC == firstTMC + 1, "TMC did not increase by one between TSV transactions.");

    log::pass("TSV verified for a multi-command transaction and the next one.");
}

void testTSVAbortAndFailure(DUOXISO7816Commands &commands, EVP_PKEY *applicationPublicKey)
{
    log::section("TEST : TSV AFTER AN ABORT AND AFTER A FAILED COMMAND");

    commands.configureTransactionSignature(TMAC_FILE_NO);

    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0xAB, 0x0A, 0xAB, 0x0A}, "Write then abort");
    abortTraced(commands);
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0x60, 0x0D, 0x00, 0x01}, "Write after the abort");
    (void)commitAndVerifyTSV(commands, applicationPublicKey, "Commit after the abort");

    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0xFA, 0x11, 0xED, 0x00}, "Write before the failure");
    requireRejected("ReadData beyond the end of the file", REASON_BOUNDARY, [&commands]()
                    { (void)commands.readData(DATA_FILE_NO, 0, DATA_FILE_SIZE + RECORD_SIZE, COMM_MODE); });
    require(commands.getTransactionMACInput().empty(), "The failed command did not discard the host side TMI.");

    // The failed command also ended the authentication
    log::traceOperation("Authenticate again after the failure", [&commands]()
                        { commands.authenticateEV2First(APP_KEY_NO, createApplicationAuthKey(TSV_TEST_CONFIG)); });
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0x60, 0x0D, 0x00, 0x02}, "Write after the failure");
    (void)commitAndVerifyTSV(commands, applicationPublicKey, "Commit after the failure");

    log::pass("TSV verified after an abort and after a failed command.");
}

// ==============================================
// TMI exclusion file map
// ==============================================

void provisionExclusionFiles(DUOXISO7816Commands &commands, const TestApplicationConfig &config)
{
    createDataFile(commands, DATA_FILE_NO);
    createBackupFile(commands, BACKUP_FILE_NO);

    DUOXTransactionMACFileOptions options;
    options.fileNo              = TMAC_FILE_NO;
    options.communicationMode   = COMM_MODE;
    options.accessRights        = createTestTransactionMACFileRights(config.readerIDRequired);
    options.mode                = DUOXTransactionMACFileMode::TransactionMAC;
    options.excludeFilesFromTMI = true;
    options.tmiExclusionFileMap = EXCLUSION_FILE_MAP;
    options.transactionMACKey   = createTransactionMACKey(config);

    log::traceOperation("Create transaction MAC file excluding the standard data file", [&commands, &options]()
                        { commands.createTransactionMACFile(options); });
}

void testTMIExclusionFileMap(DUOXISO7816Commands &commands, const ByteVector &uid)
{
    log::section("TEST : TMI EXCLUSION FILE MAP");

    const auto &config = EXCLUSION_TEST_CONFIG;
    const ByteVector excluded{0xE0, 0xE1, 0xE2, 0xE3};
    const ByteVector included{0x11, 0x12, 0x13, 0x14};

    // Host configured like the card : the excluded file is skipped on both sides
    configureTestTransactionMAC(commands, uid, config);
    log::traceOperation("Declare the TMI exclusion file map", [&commands]()
                        { commands.setTransactionMACInputExclusionFileMap(EXCLUSION_FILE_MAP); });

    writeDataTraced(commands, DATA_FILE_NO, excluded, "Write the excluded file");
    require(commands.getTransactionMACInput().empty(), "The excluded file was tracked.");
    writeDataTraced(commands, BACKUP_FILE_NO, included, "Write the included file");
    requireEqual(readDataTraced(commands, DATA_FILE_NO, excluded, "Read the excluded file"), excluded, "Read back mismatch.");
    (void)commitAndVerifyTMV(commands, "Commit with an excluded file");

    // Host not told about the exclusion : its TMI differs from the card's, verification must fail
    configureTestTransactionMAC(commands, uid, config);
    writeDataTraced(commands, DATA_FILE_NO, excluded, "Write the excluded file (host unaware)");
    writeDataTraced(commands, BACKUP_FILE_NO, included, "Write the included file");
    const auto result = commitTraced(commands, true, "Commit with an undeclared exclusion");
    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a TMV.");
    require(!commands.verifyTransactionMAC(result.mac), "The card did not exclude the file from its TMI.");

    log::pass("The card excludes the mapped file and the host reproduces it.");
}

// ==============================================
// Complete integration test
// ==============================================

/** \brief Creates the application, authenticates and provisions the transaction test files. */
void setupApplication(DUOXTestContext &context, DESFireEV2ISO7816Commands &commands, const TestApplicationConfig &config)
{
    log::section(std::string("TEST : ") + config.name + " APPLICATION SETUP");
    log::field("Application AID", formatAid(config.aid));
    log::field("Key type", config.keyType == DF_KEY_AES256 ? "AES-256" : "AES-128");

    createTestApplication(context, config);
    context.authenticateApplication(config);

    provisionTransactionFiles(commands, config);

    log::pass(std::string(config.name) + " application created, authenticated and provisioned.");
}

/** \brief Runs the transaction management suite on the three test applications (deleted at the end, even on failure). */
int runTransactionManagementTest(const std::shared_ptr<Chip> &chip, const ByteVector &uid)
{
    DUOXTestContext context(chip);

    printTestSafetyPolicy(context);

    // Launch cleanup
    context.prepare();

    auto commands = std::dynamic_pointer_cast<DESFireEV2ISO7816Commands>(chip->getCommands());
    requireNonNull(commands, "DESFireEV2ISO7816Commands unavailable on this card.");

    auto duoxISO7816Commands = context.duoxISO7816();

    // Owns the three test applications from the first creation : deleted at the end, even on failure
    duoxtest::TestApplicationCleanup cleanup(context, {AES128_TEST_CONFIG.aid, AES256_TEST_CONFIG.aid, TSV_TEST_CONFIG.aid,
                                              EXCLUSION_TEST_CONFIG.aid},
                                             false);

    TestSuite suite("DUOX TRANSACTION MANAGEMENT");

    // Each test relies on the application / files / transaction state left by the previous ones
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.beforeEach = [&cleanup]() { cleanup.arm(); };
    hooks.afterAll   = [&cleanup]() { cleanup.cleanup(); };
    suite.setHooks(hooks);

    for (const auto *config : {&AES128_TEST_CONFIG, &AES256_TEST_CONFIG})
    {
        addApplicationTransactionTests(suite, ApplicationTestTarget{
            [&context, commands, config]() { setupApplication(context, *commands, *config); },
            [&context, config]() { context.authenticateApplication(*config); },
            *commands, uid, *config});
    }

    // TSV : the public key is shared between the setup test and the commit test
    EVPKeyPtr applicationKey(nullptr, &EVP_PKEY_free);

    suite.add("[TSV] Application setup and ECC key provisioning",
              [&context, &duoxISO7816Commands, &applicationKey]()
              {
                  log::section("TEST : TSV APPLICATION SETUP");
                  log::field("Application AID", formatAid(TSV_TEST_CONFIG.aid));

                  createTestApplication(context, TSV_TEST_CONFIG);
                  context.authenticateApplication(TSV_TEST_CONFIG);

                  applicationKey = decodeDUOXPublicKey(provisionTSVECCKey(context));

                  provisionTSVFiles(*duoxISO7816Commands, TSV_TEST_CONFIG);

                  log::pass("TSV application created, authenticated and provisioned.");
              });
    suite.add("[TSV] Write and commit with transaction signature",
              [&duoxISO7816Commands, &applicationKey]() { testTSVCommit(*duoxISO7816Commands, applicationKey.get()); });
    suite.add("[TSV] Read-only transaction",
              [&duoxISO7816Commands, &applicationKey]() { testTSVReadOnly(*duoxISO7816Commands, applicationKey.get()); });
    suite.add("[TSV] Multiple commands and consecutive transactions",
              [&duoxISO7816Commands, &applicationKey]() { testTSVMultipleCommands(*duoxISO7816Commands, applicationKey.get()); });
    suite.add("[TSV] After an abort and after a failed command",
              [&duoxISO7816Commands, &applicationKey]() { testTSVAbortAndFailure(*duoxISO7816Commands, applicationKey.get()); });

    suite.add("[Exclusion] Application setup and file provisioning", [&context, &duoxISO7816Commands]()
              {
                  log::section("TEST : TMI EXCLUSION APPLICATION SETUP");
                  createTestApplication(context, EXCLUSION_TEST_CONFIG);
                  context.authenticateApplication(EXCLUSION_TEST_CONFIG);
                  provisionExclusionFiles(*duoxISO7816Commands, EXCLUSION_TEST_CONFIG);
                  log::pass("TMI exclusion application created, authenticated and provisioned.");
              });
    suite.add("[Exclusion] TMI exclusion file map",
              [&duoxISO7816Commands, &uid]() { testTMIExclusionFileMap(*duoxISO7816Commands, uid); });

    // Last of the suite : the application cannot commit anymore afterwards
    suite.add("[Exclusion] TMC limit reached",
              [commands, &uid]() { testTMCLimit(*commands, uid, EXCLUSION_TEST_CONFIG); });

    return suite.run();
}

} // namespace

// ==============================================
// Main
// ==============================================

int main()
{
    log::banner("DUOX REAL CARD TRANSACTION MANAGEMENT TEST");

    try
    {
        if (CARD_PREPARATION_MODE == duoxtest::CardPreparationMode::EraseCard)
        {
            log::warn("CARD_PREPARATION_MODE = EraseCard");
            log::warn("ALL applications and files will be deleted (unless a protected application is present).");
            log::warn("This test must only be run on a dedicated test card.");
        }
        else
        {
            log::info("CARD_PREPARATION_MODE = DeleteTestApplications");
            log::info("Only the dedicated test applications may be deleted.");
        }

        CardSession session(cardReaderName());
        session.waitForCard();

        if (!duoxtest::isDUOXCard(session.chip()))
        {
            log::info("Card is not a DUOX card. Nothing will be modified.");
            return EXIT_SUCCESS;
        }

        log::info("Card is a DUOX card.");

        const auto uid = session.reader()->getNumber(session.chip());
        log::field("UID length", std::to_string(uid.size()) + " bytes");

        // Execute the actual test. The cleanup owns the test applications after their creation.
        return runTransactionManagementTest(session.chip(), uid);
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

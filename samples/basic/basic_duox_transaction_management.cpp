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

using namespace logicalaccess;
using namespace basic_test;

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

struct TestApplicationConfig
{
    const char *name;
    std::uint32_t aid;
    DESFireKeyType keyType;
    const char *authenticationKeyHex;
    const char *transactionMACKeyHex;
};

// EraseCard : full PICC erase (refused when a protected application is present)
// Change to DeleteTestApplications to preserve unrelated card applications
constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

// Select the behavior of the TMAC file being created.
constexpr TransactionMACReaderIDPolicy TMAC_READER_ID_POLICY = TransactionMACReaderIDPolicy::Required;

// Reserve this AID exclusively for this test
constexpr std::uint32_t AES128_TEST_APPLICATION_AID = 0x123456;
constexpr std::uint32_t AES256_TEST_APPLICATION_AID = 0x123457;
constexpr std::uint32_t TSV_TEST_APPLICATION_AID    = 0x123458;

constexpr std::uint8_t APP_KEY_NO         = 0;

// Test application file identifiers
constexpr std::uint8_t DATA_FILE_NO   = 1;
constexpr std::uint8_t BACKUP_FILE_NO = 2;
constexpr std::uint8_t VALUE_FILE_NO  = 3;
constexpr std::uint8_t RECORD_FILE_NO = 4;
constexpr std::uint8_t TMAC_FILE_NO   = 5;

// File configuration
constexpr unsigned int DATA_FILE_SIZE  = 64;
constexpr unsigned int RECORD_SIZE     = 16;
constexpr unsigned int RECORD_CAPACITY = 4;

// Communication modes
// Verify the required modes against the card and library implementation
constexpr EncryptionMode COMM_MODE = EncryptionMode::CM_PLAIN;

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
                                                   TEST_AES128_TMAC_KEY_HEX};

constexpr TestApplicationConfig AES256_TEST_CONFIG{"AES-256", AES256_TEST_APPLICATION_AID,
                                                   DF_KEY_AES256, TEST_AES256_AUTH_KEY_HEX,
                                                   TEST_AES256_TMAC_KEY_HEX};

constexpr TestApplicationConfig TSV_TEST_CONFIG{"TSV", TSV_TEST_APPLICATION_AID,
                                                DF_KEY_AES, TEST_AES128_AUTH_KEY_HEX,
                                                TEST_AES128_TMAC_KEY_HEX};


constexpr std::size_t TMRI_SIZE = 16;

// ECC configuration
constexpr std::uint8_t TSV_ECC_KEY_NO        = 0;
constexpr std::uint32_t DUOX_TEST_KUC_LIMIT  = 0;      // No key-usage limit
constexpr std::uint16_t DUOX_TEST_KEY_POLICY = 0x0040; // Enables ECC-based Transaction Signature

constexpr auto DUOX_COMM_MODE = logicalaccess::CM_ENCRYPT;

constexpr std::uint8_t DUOX_TEST_WRITE_AR  = 0x0E; // Free access
constexpr std::uint8_t DUOX_COMM_MODE_BITS = static_cast<std::uint8_t>(DUOX_COMM_MODE) << 4;
constexpr std::uint8_t DUOX_TEST_WRITE_ACCESS = DUOX_TEST_WRITE_AR | DUOX_COMM_MODE_BITS; // Free access

// ==============================================
// Helpers
// ==============================================

// Decode a three-byte little-endian integer used in DESFire file settings
std::uint32_t decodeU24(const unsigned char value[3])
{
    return static_cast<std::uint32_t>(value[0]) |
           (static_cast<std::uint32_t>(value[1]) << 8U) |
           (static_cast<std::uint32_t>(value[2]) << 16U);
}

/** \brief Returns the buffer length, checked against the maximum DESFire command length. */
unsigned int checkedLength(const ByteVector &data)
{
    const auto maxLength = static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());
    require(data.size() <= maxLength, "Buffer length exceeds the supported DESFire command length.");

    return static_cast<unsigned int>(data.size());
}

// ==============================================
// Traced transaction operations
// ==============================================

void writeDataTraced(DESFireEV2ISO7816Commands &commands, unsigned char fileNo,
                     const ByteVector &data, const std::string &description)
{
    log::traceOperation(description, [&commands, &data, &fileNo]() { commands.writeData(fileNo, 0, data, COMM_MODE); });
}

ByteVector readDataTraced(DESFireEV2ISO7816Commands &commands, unsigned char fileNo,
                          const ByteVector &expected, const std::string &description)
{
    ByteVector actual;
    log::traceOperation(description, [&actual, &commands, &expected, &fileNo]() { actual = commands.readData(fileNo, 0, checkedLength(expected), COMM_MODE); });
    return actual;
}

CommitTransactionResult commitTraced(DESFireEV2ISO7816Commands &commands, bool returnTmac, const std::string &description)
{
    CommitTransactionResult result{};
    log::traceOperation(description, [&commands, &result, &returnTmac]() { result = commands.commitTransaction(returnTmac); });
    return result;
}

void abortTraced(DESFireEV2ISO7816Commands &commands)
{
    log::traceOperation("Abort transaction", [&commands]() { commands.abortTransaction(); });
}

ByteVector createTestReaderID()
{
    return ByteVector{0x28, 0xBF, 0x19, 0x82, 0xBE, 0x08, 0x6F, 0xBC,
                      0x60, 0xA2, 0x2D, 0xAE, 0xB6, 0x66, 0x13, 0xEE};
}

ByteVector commitReaderIDTraced(DESFireEV2ISO7816Commands &commands)
{
    const auto readerID = createTestReaderID();
    require(readerID.size() == TMRI_SIZE, "Reader ID must contain exactly 16 bytes.");

    ByteVector response;
    log::traceOperation("Commit transaction reader ID", [&commands, &readerID, &response]() { response = commands.commitReaderID(readerID); });
    return response;
}

constexpr bool readerIDRequired()
{
    return TMAC_READER_ID_POLICY == TransactionMACReaderIDPolicy::Required;
}

/** \brief Starts a transaction : commits a Reader ID first when the TMAC policy requires one. */
void beginTestTransaction(DESFireEV2ISO7816Commands &commands)
{
    if (readerIDRequired())
        (void)commitReaderIDTraced(commands);
}

// ==============================================
// Access Rights
// ==============================================

DESFireAccessRights createTestDataFileRights()
{
    return DESFireAccessRights{
        AR_FREE, // Read
        AR_FREE, // Write
        AR_FREE, // Read/write
        AR_FREE  // Change access rights
    };
}

DESFireAccessRights createTestValueFileRights()
{
    return DESFireAccessRights{
        AR_FREE, // Read
        AR_FREE, // Credit/debit access
        AR_FREE, // Read/write
        AR_FREE  // Change access rights
    };
}

DESFireAccessRights createTestRecordFileRights()
{
    return DESFireAccessRights{
        AR_FREE, // Read
        AR_FREE, // Write
        AR_FREE, // Read/write
        AR_FREE  // Change access rights
    };
}

DESFireAccessRights createTestTransactionMACFileRights()
{
    if (TMAC_READER_ID_POLICY == TransactionMACReaderIDPolicy::Required)
        return DESFireAccessRights{AR_FREE, AR_NEVER, AR_FREE, AR_FREE};

    return DESFireAccessRights{AR_FREE, AR_NEVER, AR_NEVER, AR_FREE};
}

// ==============================================
// Keys
// ==============================================

std::shared_ptr<DESFireKey> createTestApplicationAuthKey(const TestApplicationConfig &config)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(config.keyType);
    key->fromString(config.authenticationKeyHex);
    return key;
}

std::shared_ptr<DESFireKey> createTestTransactionMACKey(const TestApplicationConfig &config)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(config.keyType);
    key->fromString(config.transactionMACKeyHex);
    key->setKeyVersion(0x01);
    return key;
}

// ==============================================
// DUOX test context
// ==============================================

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{AES128_TEST_CONFIG.name, AES128_TEST_CONFIG.aid},
                                      {AES256_TEST_CONFIG.name, AES256_TEST_CONFIG.aid},
                                      {TSV_TEST_CONFIG.name, TSV_TEST_CONFIG.aid}};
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
        DUOXTestCard::authenticateApplication(config.aid, APP_KEY_NO, createTestApplicationAuthKey(config));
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
// File creation and configuration
// ==============================================

void createDataFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo)
{
    const auto rights = createTestDataFileRights();
    log::traceOperation("Create standard data file " + std::to_string(fileNo), [&commands, &fileNo, &rights]()
                   {
                       commands.createStdDataFile(fileNo, COMM_MODE, rights, DATA_FILE_SIZE, 0x0000, false);
                   });
}

void createBackupFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo)
{
    const auto rights = createTestDataFileRights();
    log::traceOperation("Create backup data file " + std::to_string(fileNo), [&commands, &fileNo, &rights]()
                   {
                       commands.createBackupFile(fileNo, COMM_MODE, rights, DATA_FILE_SIZE, 0x0000, false);
                   });
}

void createValueFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo)
{
    const auto rights = createTestValueFileRights();
    log::traceOperation("Create value file " + std::to_string(fileNo), [&commands, &fileNo, &rights]()
        {
            commands.createValueFile(fileNo, COMM_MODE, rights, 0, 1000, 100, true);
        });
}

void createRecordFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo)
{
    const auto rights = createTestRecordFileRights();
    log::traceOperation("Create linear record file " + std::to_string(fileNo), [&commands, &fileNo, &rights]()
                   {
                       commands.createLinearRecordFile(fileNo, COMM_MODE, rights,
                                                       RECORD_SIZE, RECORD_CAPACITY,
                                                       0x0000, false);
                   });
}

void createTransactionMACFile(DESFireEV2ISO7816Commands &commands, const TestApplicationConfig &config)
{
    const auto rights = createTestTransactionMACFileRights();
    const auto key    = createTestTransactionMACKey(config);

    log::traceOperation(std::string("Create ") + config.name + " transaction MAC file", [&commands, &key, &rights]()
        {
            commands.createTransactionMACFile(TMAC_FILE_NO, COMM_MODE, rights, key);
        });
}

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

    const auto key = createTestTransactionMACKey(config);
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

void configureTestTransactionMAC(DESFireEV2ISO7816Commands &commands,
                                 const ByteVector &uid,
                                 const TestApplicationConfig &config)
{
    const bool supportedUIDSize = uid.size() == 4 || uid.size() == 7 || uid.size() == 10;

    require(supportedUIDSize, "Unsupported UID length for TMAC verification. Expected 4 (EV3 only), 7 or 10 bytes.");

    const auto key = createTestTransactionMACKey(config);

    log::traceOperation(
        std::string("Configure host side ") + config.name + " transaction MAC verification", [&commands, &key, &uid]()
        {
            commands.configureTransactionMAC(key->getData(), uid, TMAC_FILE_NO);
        });
}

// ==============================================
// File settings validation
// ==============================================

void testAllFileSettings(DESFireEV2ISO7816Commands &commands)
{
    log::section("TEST : GET FILE SETTINGS - ALL FILE TYPES");

    // DESFire file type identifiers
    constexpr unsigned char STANDARD_DATA_FILE = 0x00;
    constexpr unsigned char BACKUP_DATA_FILE   = 0x01;
    constexpr unsigned char VALUE_FILE         = 0x02;
    constexpr unsigned char LINEAR_RECORD_FILE = 0x03;
    constexpr unsigned char TMAC_FILE          = 0x05;

    const auto checkFileType = [&commands](unsigned char fileNo, unsigned char expectedType, const std::string &description)
    {
        log::traceOperation("GetFileSettings : " + description, [&commands, &description, &expectedType, &fileNo]()
                       {
                           const auto settings = commands.getFileSettings(fileNo);

                           require(settings.fileType == expectedType,
                                   description + " : unexpected file type. Expected " +
                                       std::to_string(expectedType) + ", got " +
                                       std::to_string(settings.fileType));
                       });
    };

    // 1 - Standard data file : validate file type and size
    log::traceOperation("GetFileSettings : standard data file", [&STANDARD_DATA_FILE, &commands]()
                   {
                       const auto settings = commands.getFileSettings(DATA_FILE_NO);
                       require(settings.fileType == STANDARD_DATA_FILE, "Standard file : incorrect file type.");

                       const auto dataSettings = settings.getDataFile();
                       const auto size         = decodeU24(dataSettings.fileSize);
                       require(size == DATA_FILE_SIZE, "Standard file : incorrect file size.");
                   });

    // 2 - Backup data file : validate file type and size
    log::traceOperation("GetFileSettings : backup data file",
                   [&BACKUP_DATA_FILE, &commands]()
                   {
                       const auto settings = commands.getFileSettings(BACKUP_FILE_NO);

                       require(settings.fileType == BACKUP_DATA_FILE, "Backup file : incorrect file type.");

                       const auto dataSettings = settings.getDataFile();
                       const auto size         = decodeU24(dataSettings.fileSize);

                       require(size == DATA_FILE_SIZE, "Backup file : incorrect file size.");
                   });

    // 3 - Value file : validate limits and limited credit configuration
    log::traceOperation("GetFileSettings : value file",
        [&VALUE_FILE, &commands]()
        {
            const auto settings = commands.getFileSettings(VALUE_FILE_NO);

            require(settings.fileType == VALUE_FILE, "Value file : incorrect file type.");

            const auto valueSettings = settings.getValueFile();

            require(valueSettings.lowerLimit == 0, "Value file : incorrect lower limit.");
            require(valueSettings.upperLimit == 1000, "Value file : incorrect upper limit.");
            require(valueSettings.limitedCreditEnabled, "Value file : limited credit should be enabled.");
        });

    // 4 - Linear record file : validate record size, capacity, and initial count
    log::traceOperation("GetFileSettings : linear record file",
        [&LINEAR_RECORD_FILE, &commands]()
        {
            const auto settings = commands.getFileSettings(RECORD_FILE_NO);

            require(settings.fileType == LINEAR_RECORD_FILE, "Record file : incorrect file type.");

            const auto recordSettings = settings.getRecordFile();
            const auto recordSize = decodeU24(recordSettings.recordSize);
            const auto maxRecords = decodeU24(recordSettings.maxNumberRecords);
            const auto currentRecords = decodeU24(recordSettings.currentNumberRecords);

            require(recordSize == RECORD_SIZE, "Record file : incorrect record size.");
            require(maxRecords == RECORD_CAPACITY, "Record file : incorrect maximum record count.");
            require(currentRecords == 0, "Record file : expected an empty file before tests.");
        });

    // 5 - Transaction MAC file : validate file type
    checkFileType(TMAC_FILE_NO, TMAC_FILE, "transaction MAC file");

    log::pass("GetFileSettings validated all five file types.");
}

// ==============================================
// Transaction tests
// ==============================================

void testStandardDataFile(DESFireEV2ISO7816Commands &commands)
{
    log::section("TEST : STANDARD DATA FILE");

    const ByteVector expected{0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80};

    // Start a transaction using the configured Reader ID policy.
    beginTestTransaction(commands);

    // Perform the operations being tested
    writeDataTraced(commands, DATA_FILE_NO, expected, "Write standard data file");

    const auto actual = readDataTraced(commands, DATA_FILE_NO, expected, "Read standard data file");

    requireEqual(actual, expected, "Standard file read-back mismatch.");

    // Explicitly finish the transaction
    const auto result = commitTraced(commands, true, "Commit standard data file transaction");

    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a TMV.");

    log::pass("Standard data read/write.");
}

void testBackupCommit(DESFireEV2ISO7816Commands &commands)
{
    log::section("TEST : BACKUP FILE COMMIT");

    const ByteVector expected{0xA1, 0xA2, 0xA3, 0xA4, 0xB1, 0xB2, 0xB3, 0xB4};
    
    // Transaction 1 : stage and commit the backup-file update
    beginTestTransaction(commands);

    writeDataTraced(commands, BACKUP_FILE_NO, expected, "Stage backup file data");

    // Commit the staged update and retrieve the TMV
    const auto result = commitTraced(commands, true, "Commit backup file transaction");

    require(result.type == CommitTransactionResult::Type::MAC, "Expected a transaction MAC from CommitTransaction.");

    // Verify that the committed data is actually present
    // and separate transaction if configured TMAC requires CommitReaderID before next transaction
    beginTestTransaction(commands);

    const auto actual = readDataTraced(commands, BACKUP_FILE_NO, expected, "Verify committed backup file data");

    // Close the transaction containing the verification read
    const auto readResult = commitTraced(commands, true, "Commit backup verification-read transaction");

    require(readResult.type == CommitTransactionResult::Type::MAC, "Verification-read commit did not return a TMV.");

    requireEqual(actual, expected, "Backup file mismatch after commit.");

    log::pass("Backup file committed and verified.");
}

void testAbort(DESFireEV2ISO7816Commands &commands)
{
    log::section("TEST : ABORT TRANSACTION");

    const ByteVector original{0xA1, 0xA2, 0xA3, 0xA4, 0xB1, 0xB2, 0xB3, 0xB4};
    const ByteVector staged{0xFE, 0xED, 0xFA, 0xCE, 0xDE, 0xAD, 0xBE, 0xEF};

    // Start the transaction that will be aborted
    beginTestTransaction(commands);
    // Verify the committed baseline before starting the abort test
    const auto before = readDataTraced(commands, BACKUP_FILE_NO, original, "Read backup file baseline");
    const auto readResult = commitTraced(commands, true, "Commit transaction");

    require(readResult.type == CommitTransactionResult::Type::MAC, "Baseline read transaction did not return a TMV.");

    requireEqual(before, original, "Abort test requires the known committed baseline.");

    writeDataTraced(commands, BACKUP_FILE_NO, staged, "Stage data for abort test");

    abortTraced(commands);
    
    beginTestTransaction(commands);
    const auto after = readDataTraced(commands, BACKUP_FILE_NO, original, "Verify backup file data after abort");
    (void)commitTraced(commands, true, "Commit transaction");

    requireEqual(after, original, "Abort did not restore the committed backup file contents.");
    
    log::pass("Abort restored the committed baseline.");
}

void testValueFile(DESFireEV2ISO7816Commands &commands)
{
    log::section("TEST : VALUE FILE");

    constexpr std::int32_t INITIAL_VALUE  = 100;
    constexpr unsigned int CREDIT_AMOUNT  = 25;
    constexpr unsigned int DEBIT_AMOUNT   = 10;
    constexpr std::int32_t EXPECTED_VALUE = INITIAL_VALUE + CREDIT_AMOUNT - DEBIT_AMOUNT;

    const auto readValue = [&commands](const std::string &stage)
    {
        const auto value = commands.getValue(VALUE_FILE_NO, COMM_MODE);
        log::info(stage + " : " + std::to_string(value));
        return value;
    };

    // Required if the configured TMAC file enables CommitReaderID
    beginTestTransaction(commands);

    // Check the committed baseline
    require(readValue("Initial committed value") == INITIAL_VALUE, "Unexpected initial value.");

    // Stage credit
    log::traceOperation("Credit value file", [&CREDIT_AMOUNT, &commands]() { commands.credit(VALUE_FILE_NO, CREDIT_AMOUNT, COMM_MODE); });

    // Pending changes are not visible through GetValue
    require(readValue("Value before commit after credit") == INITIAL_VALUE,
            "Unexpected committed value before transaction commit.");

    // Stage debit in the same transaction
    log::traceOperation("Debit value file", [&DEBIT_AMOUNT, &commands]() { commands.debit(VALUE_FILE_NO, DEBIT_AMOUNT, COMM_MODE); });

    require(readValue("Value before commit after debit") == INITIAL_VALUE,
            "Unexpected committed value before transaction commit.");

    // Apply the pending changes
    log::traceOperation("Commit value file transaction", [&commands]() { (void)commands.commitTransaction(false); });

    // Verify the new committed value
    const auto committed = readValue("Value after commit");

    log::info("Expected committed value : " + std::to_string(EXPECTED_VALUE));

    require(committed == EXPECTED_VALUE, "Committed value mismatch : expected " +
                                             std::to_string(EXPECTED_VALUE) + ", got " +
                                             std::to_string(committed));

    log::pass("Value operations and commit.");
}

void testRecordFile(DESFireEV2ISO7816Commands &commands)
{
    log::section("TEST : LINEAR RECORD FILE");

    const ByteVector record{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                            0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10};
    
    // Transaction 1 : write and commit the record
    beginTestTransaction(commands);

    log::traceOperation("Write linear record", [&commands, &record]() { commands.writeRecord(RECORD_FILE_NO, 0, record, COMM_MODE); });

    // Commit the record before reading it
    (void)commitTraced(commands, false, "Commit record write transaction");

    // Transaction 2 : read the committed record
    beginTestTransaction(commands);
    log::traceOperation("Read linear record", [&commands, &record]()
                   {
                       const auto actual = commands.readRecords(RECORD_FILE_NO,
                                                                0, // Latest record
                                                                1, // One record
                                                                COMM_MODE);

                       requireEqual(actual, record, "Record file read back mismatch.");
                   });
    // Close the read transaction
    (void)commitTraced(commands, false, "Commit record read transaction");

    log::pass("Record write/read/commit.");
}

void testTMVWithoutReaderID(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                            const TestApplicationConfig &config)
{
    log::section("TEST : TMV WITHOUT CommitReaderID");

    configureTestTransactionMAC(commands, uid, config);
    commands.resetTransactionMACInput();

    // Create a non-empty TMI using an operation included in TMAC
    const ByteVector expected{0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80};

    writeDataTraced(commands, DATA_FILE_NO, expected, "Initialize data file");

    const auto actual = readDataTraced(commands, DATA_FILE_NO, expected,
                                       "Read data without committing Reader ID");

    requireEqual(actual, expected, "ReadData returned unexpected data.");

    const auto tmiBeforeCommit = commands.getTransactionMACInput();

    require(!tmiBeforeCommit.empty(), "Expected ReadData to populate the TMI.");

    log::info("TMI before commit: " + toHex(tmiBeforeCommit));

    const auto result = commitTraced(commands, true, "Commit without Reader ID");

    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a TMV.");

    require(commands.verifyTransactionMAC(result.mac), "TMV verification failed without Reader ID.");

    log::info("TMC : " + std::to_string(commands.decodeTransactionMACCounter(result)));
    log::info("TMV : " + toHex(result.mac.tmv));

    log::pass("CommitTransaction without Reader ID.");
}

void testTMVReturned(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                     const TestApplicationConfig &config)
{
    log::section("TEST : TMV returned by CommitTransaction");

    configureTestTransactionMAC(commands, uid, config);

    log::traceOperation("Reset host side TMAC input", [&commands]() { commands.resetTransactionMACInput(); });

    require(commands.getTransactionMACInput().empty(), "Host-side TMI was not cleared at test start.");

    // Set the reader ID before performing operations in this transaction
    (void)commitReaderIDTraced(commands);

    const auto result = commitTraced(commands, true, "Commit without changes");

    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a TMV.");

    log::info("TMC : " + std::to_string(commands.decodeTransactionMACCounter(result)));
    log::info("TMV : " + toHex(result.mac.tmv));

    require(result.mac.tmv.size() == 8, "Invalid TMV length.");

    require(commands.verifyTransactionMAC(result.mac), "Returned TMV does not match host side computation.");

    log::pass("TMV returned by CommitTransaction.");
}

void testTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                        const TestApplicationConfig &config)
{
    log::section("TEST : TRANSACTION MAC");

    configureTestTransactionMAC(commands, uid, config);

    log::traceOperation("Reset host side TMAC input", [&commands]() { commands.resetTransactionMACInput(); });

    // Set the reader ID before performing operations in this transaction
    const auto readerResponse = commitReaderIDTraced(commands);

    log::info("CommitReaderID response length : " + std::to_string(readerResponse.size()));

    const ByteVector payload{0xDE, 0xAD, 0xBE, 0xEF};

    writeDataTraced(commands, DATA_FILE_NO, payload, "Write TMAC test payload");

    const auto tmi = commands.getTransactionMACInput();

    require(!tmi.empty(), "Expected a non-empty TMI before commit.");

    const auto result = commitTraced(commands, true, "Commit TMAC test transaction");
    
    require(result.type == CommitTransactionResult::Type::MAC, "Commit did not return a transaction MAC.");

    log::info("Returned TMC : " + std::to_string(commands.decodeTransactionMACCounter(result)));

    log::traceOperation("Verify transaction MAC", [&commands, &result]()
                   {
                       require(commands.verifyTransactionMAC(result.mac), "Transaction MAC verification failed.");
                   });

    auto tampered = result.mac;
    tampered.tmv[0] ^= 0x01;

    log::traceOperation("Reject tampered transaction MAC", [&commands, &tampered]()
                   {
                       require(!commands.verifyTransactionMAC(tampered), "TMAC verification accepted a modified TMV.");
                   });

    log::pass("TMAC verification and tamper detection.");
}

void testMultipleTransactionMAC(DESFireEV2ISO7816Commands &commands,
                                const ByteVector &uid,
                                const TestApplicationConfig &config)
{
    log::section("TEST : TRANSACTION MAC WITH MULTIPLE COMMANDS");

    configureTestTransactionMAC(commands, uid, config);

    log::traceOperation("Reset host-side TMAC input", [&commands]() { commands.resetTransactionMACInput(); });

    require(commands.getTransactionMACInput().empty(), "Host-side TMI was not cleared at test start.");

    // Start the transaction
    const auto readerResponse = commitReaderIDTraced(commands);

    log::info("CommitReaderID response length : " + std::to_string(readerResponse.size()));

    // Command 1 : WriteData
    const ByteVector payload{0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x33, 0x44};

    writeDataTraced(commands, DATA_FILE_NO, payload, "Write TMAC test payload");

    // Command 2 : ReadData
    // This is included deliberately to test accumulation of multiple command types in the same transaction
    const auto actual = readDataTraced(commands, DATA_FILE_NO, payload, "Read TMAC test payload");

    requireEqual(actual, payload, "TMAC test payload read-back mismatch.");

    // Command 3 : GetValue
    // This adds a third operation to the same transaction

    log::traceOperation("Get value file", [&commands]() { return commands.getValue(VALUE_FILE_NO, COMM_MODE); });

    // Snapshot the exact input before commit clears the active TMI
    const auto tmiBeforeCommit = commands.getTransactionMACInput();

    require(!tmiBeforeCommit.empty(), "Expected a non-empty TMI before commit.");

    // Commit exactly once for the transaction under test
    const auto result = commitTraced(commands, true, "Commit multi-command TMAC transaction");

    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a TMV.");

    log::info("Returned TMC : " + std::to_string(commands.decodeTransactionMACCounter(result)));
    log::info("Returned TMV : " + BufferHelper::getHex(ByteVector(result.mac.tmv.begin(), result.mac.tmv.end())));

    // Verify using the saved committed TMI
    log::traceOperation("Verify transaction MAC",
                   [&commands, &result]()
                   {
                       require(commands.verifyTransactionMAC(result.mac), "Transaction MAC verification failed.");
                   });

    log::pass("Multi-command TMAC verification.");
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

    log::pass("TSV verification and tamper detection.");
}

// ==============================================
// Complete integration test
// ==============================================

void setupApplication(DUOXTestContext &context, DESFireEV2ISO7816Commands &commands, const TestApplicationConfig &config)
{
    log::section(std::string("TEST : ") + config.name + " APPLICATION SETUP");
    log::field("Application AID", formatAid(config.aid));
    log::field("Key type", config.keyType == DF_KEY_AES256 ? "AES-256" : "AES-128");

    createTestApplication(context, config);
    context.authenticateApplication(config);

    createDataFile(commands, DATA_FILE_NO);
    createBackupFile(commands, BACKUP_FILE_NO);
    createValueFile(commands, VALUE_FILE_NO);
    createRecordFile(commands, RECORD_FILE_NO);
    createTransactionMACFile(commands, config);

    log::pass(std::string(config.name) + " application created, authenticated and provisioned.");
}

/**
 * \brief Objects shared by the transaction tests of one test application.
 *
 * Non-owning : every referenced object outlives TestSuite::run(). Captured by value by the test lambdas,
 * so that no lambda captures a local by reference.
 */
struct ApplicationTestTarget
{
    DUOXTestContext &context;
    DESFireEV2ISO7816Commands &commands;
    const ByteVector &uid;
    const TestApplicationConfig &config;
};

/** \brief Registers the transaction tests of one test application (setup first : later tests depend on its files). */
void addApplicationTransactionTests(TestSuite &suite, const ApplicationTestTarget &target)
{
    const std::string prefix = std::string("[") + target.config.name + "] ";

    suite.add(prefix + "Application setup and file provisioning",
              [target]() { setupApplication(target.context, target.commands, target.config); });
    suite.add(prefix + "GetFileSettings : all file types", [target]() { testAllFileSettings(target.commands); });
    suite.add(prefix + "Standard data file", [target]() { testStandardDataFile(target.commands); });
    suite.add(prefix + "Backup file commit", [target]() { testBackupCommit(target.commands); });
    suite.add(prefix + "Transaction abort", [target]() { testAbort(target.commands); });
    suite.add(prefix + "Value file", [target]() { testValueFile(target.commands); });
    suite.add(prefix + "Linear record file", [target]() { testRecordFile(target.commands); });

    if (readerIDRequired())
    {
        suite.add(prefix + "TMV returned by CommitTransaction",
                  [target]() { testTMVReturned(target.commands, target.uid, target.config); });
        suite.add(prefix + "Transaction MAC and tamper detection",
                  [target]() { testTransactionMAC(target.commands, target.uid, target.config); });
        suite.add(prefix + "Transaction MAC with multiple commands",
                  [target]() { testMultipleTransactionMAC(target.commands, target.uid, target.config); });
    }
    else
    {
        suite.add(prefix + "Transaction MAC without CommitReaderID",
                  [target]() { testTMVWithoutReaderID(target.commands, target.uid, target.config); });
    }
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
    duoxtest::TestApplicationCleanup cleanup(context, {AES128_TEST_CONFIG.aid, AES256_TEST_CONFIG.aid, TSV_TEST_CONFIG.aid},
                                             false);

    TestSuite suite("DUOX TRANSACTION MANAGEMENT");

    // Each test relies on the application / files / transaction state left by the previous ones
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.beforeEach = [&cleanup]() { cleanup.arm(); };
    hooks.afterAll   = [&cleanup]() { cleanup.cleanup(); };
    suite.setHooks(hooks);

    addApplicationTransactionTests(suite, ApplicationTestTarget{context, *commands, uid, AES128_TEST_CONFIG});
    addApplicationTransactionTests(suite, ApplicationTestTarget{context, *commands, uid, AES256_TEST_CONFIG});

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

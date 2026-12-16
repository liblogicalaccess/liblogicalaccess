/**
 * \file transaction_test_cases.cpp
 * \brief Shared Transaction Management test cases (see transaction_test_cases.hpp).
 *
 * Originally moved from basic_duox_transaction_management.cpp; the Reader ID policy is a property of each
 * test application. The lifecycle tests check that card and host side transaction state agree
 * (failed command, reselection, empty commit / abort, CommitReaderID position, authentication).
 */

#include <common/transaction_test_cases.hpp>

#include <common/test_assert.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>

#include <limits>

namespace basic_test
{
namespace transactiontest
{

using namespace logicalaccess;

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

/** \brief Starts a transaction : commits a Reader ID first when the application TMAC file requires one. */
void beginTestTransaction(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    if (config.readerIDRequired)
        (void)commitReaderIDTraced(commands);
}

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

DESFireAccessRights createTestTransactionMACFileRights(bool readerIDRequired)
{
    // CommitReaderID access right (third entry) : free when a Reader ID is required, never otherwise
    if (readerIDRequired)
        return DESFireAccessRights{AR_FREE, AR_NEVER, AR_FREE, AR_FREE};

    return DESFireAccessRights{AR_FREE, AR_NEVER, AR_NEVER, AR_FREE};
}

std::shared_ptr<DESFireKey> createApplicationAuthKey(const TransactionTestApplication &config)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(config.keyType);
    key->fromString(config.authenticationKeyHex);
    return key;
}

std::shared_ptr<DESFireKey> createTransactionMACKey(const TransactionTestApplication &config)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(config.keyType);
    key->fromString(config.transactionMACKeyHex);
    key->setKeyVersion(0x01);
    return key;
}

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

void createTransactionMACFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    const auto rights = createTestTransactionMACFileRights(config.readerIDRequired);
    const auto key    = createTransactionMACKey(config);

    log::traceOperation(std::string("Create ") + config.name + " transaction MAC file", [&commands, &key, &rights]()
        {
            commands.createTransactionMACFile(TMAC_FILE_NO, COMM_MODE, rights, key);
        });
}

void configureTestTransactionMAC(DESFireEV2ISO7816Commands &commands,
                                 const ByteVector &uid,
                                 const TransactionTestApplication &config)
{
    const bool supportedUIDSize = uid.size() == 4 || uid.size() == 7 || uid.size() == 10;

    require(supportedUIDSize, "Unsupported UID length for TMAC verification. Expected 4 (EV3 only), 7 or 10 bytes.");

    const auto key = createTransactionMACKey(config);

    log::traceOperation(
        std::string("Configure host side ") + config.name + " transaction MAC verification", [&commands, &config, &key, &uid]()
        {
            commands.configureTransactionMAC(key->getData(), uid, TMAC_FILE_NO);
            // Same configuration as the card's Transaction MAC file : the library then refuses a commit
            // that the card would reject for a missing CommitReaderID
            commands.setTransactionReaderIDRequired(config.readerIDRequired);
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

void testStandardDataFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    log::section("TEST : STANDARD DATA FILE");

    const ByteVector expected{0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80};

    // Start a transaction using the configured Reader ID policy.
    beginTestTransaction(commands, config);

    // Perform the operations being tested
    writeDataTraced(commands, DATA_FILE_NO, expected, "Write standard data file");

    const auto actual = readDataTraced(commands, DATA_FILE_NO, expected, "Read standard data file");

    requireEqual(actual, expected, "Standard file read-back mismatch.");

    // Explicitly finish the transaction
    const auto result = commitTraced(commands, true, "Commit standard data file transaction");

    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a TMV.");

    log::pass("Standard data read/write.");
}

void testBackupCommit(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    log::section("TEST : BACKUP FILE COMMIT");

    const ByteVector expected{0xA1, 0xA2, 0xA3, 0xA4, 0xB1, 0xB2, 0xB3, 0xB4};
    
    // Transaction 1 : stage and commit the backup-file update
    beginTestTransaction(commands, config);

    writeDataTraced(commands, BACKUP_FILE_NO, expected, "Stage backup file data");

    // Commit the staged update and retrieve the TMV
    const auto result = commitTraced(commands, true, "Commit backup file transaction");

    require(result.type == CommitTransactionResult::Type::MAC, "Expected a transaction MAC from CommitTransaction.");

    // Verify that the committed data is actually present
    // and separate transaction if configured TMAC requires CommitReaderID before next transaction
    beginTestTransaction(commands, config);

    const auto actual = readDataTraced(commands, BACKUP_FILE_NO, expected, "Verify committed backup file data");

    // Close the transaction containing the verification read
    const auto readResult = commitTraced(commands, true, "Commit backup verification-read transaction");

    require(readResult.type == CommitTransactionResult::Type::MAC, "Verification-read commit did not return a TMV.");

    requireEqual(actual, expected, "Backup file mismatch after commit.");

    log::pass("Backup file committed and verified.");
}

void testAbort(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    log::section("TEST : ABORT TRANSACTION");

    const ByteVector original{0xA1, 0xA2, 0xA3, 0xA4, 0xB1, 0xB2, 0xB3, 0xB4};
    const ByteVector staged{0xFE, 0xED, 0xFA, 0xCE, 0xDE, 0xAD, 0xBE, 0xEF};

    // Start the transaction that will be aborted
    beginTestTransaction(commands, config);
    // Verify the committed baseline before starting the abort test
    const auto before = readDataTraced(commands, BACKUP_FILE_NO, original, "Read backup file baseline");
    const auto readResult = commitTraced(commands, true, "Commit transaction");

    require(readResult.type == CommitTransactionResult::Type::MAC, "Baseline read transaction did not return a TMV.");

    requireEqual(before, original, "Abort test requires the known committed baseline.");

    writeDataTraced(commands, BACKUP_FILE_NO, staged, "Stage data for abort test");

    abortTraced(commands);
    
    beginTestTransaction(commands, config);
    const auto after = readDataTraced(commands, BACKUP_FILE_NO, original, "Verify backup file data after abort");
    (void)commitTraced(commands, true, "Commit transaction");

    requireEqual(after, original, "Abort did not restore the committed backup file contents.");
    
    log::pass("Abort restored the committed baseline.");
}

void testValueFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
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
    beginTestTransaction(commands, config);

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

void testRecordFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    log::section("TEST : LINEAR RECORD FILE");

    const ByteVector record{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
                            0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10};
    
    // Transaction 1 : write and commit the record
    beginTestTransaction(commands, config);

    log::traceOperation("Write linear record", [&commands, &record]() { commands.writeRecord(RECORD_FILE_NO, 0, record, COMM_MODE); });

    // Commit the record before reading it
    (void)commitTraced(commands, false, "Commit record write transaction");

    // Transaction 2 : read the committed record
    beginTestTransaction(commands, config);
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
                            const TransactionTestApplication &config)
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
                     const TransactionTestApplication &config)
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
                        const TransactionTestApplication &config)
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
                                const TransactionTestApplication &config)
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

/** \brief Commits the current transaction, requires a TMV and verifies it against the host TMI. Returns the TMC. */
std::uint32_t commitAndVerifyTMV(DESFireEV2ISO7816Commands &commands, const std::string &description)
{
    require(!commands.getTransactionMACInput().empty(), description + " : expected a non-empty TMI before commit.");

    const auto result = commitTraced(commands, true, description);

    require(result.type == CommitTransactionResult::Type::MAC, description + " : CommitTransaction did not return a TMV.");
    require(commands.verifyTransactionMAC(result.mac), description + " : TMV does not match the host side TMI.");

    const auto tmc = commands.decodeTransactionMACCounter(result);
    log::info(description + " : TMC " + std::to_string(tmc) + ", TMV " + toHex(result.mac.tmv));
    return tmc;
}

void testValueAndRecordTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                      const TransactionTestApplication &config)
{
    log::section("TEST : TRANSACTION MAC WITH VALUE AND RECORD OPERATIONS");

    configureTestTransactionMAC(commands, uid, config);

    // Value operations : the TMI encodes each operation differently (GetValue, Credit, Debit)
    beginTestTransaction(commands, config);
    log::traceOperation("Get value file", [&commands]() { (void)commands.getValue(VALUE_FILE_NO, COMM_MODE); });
    log::traceOperation("Credit value file", [&commands]() { commands.credit(VALUE_FILE_NO, 5, COMM_MODE); });
    log::traceOperation("Debit value file", [&commands]() { commands.debit(VALUE_FILE_NO, 3, COMM_MODE); });
    (void)commitAndVerifyTMV(commands, "Commit value operations");

    // Record operations : WriteRecord then ReadRecords (record size taken from the file settings)
    const ByteVector record{0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28,
                            0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x30};

    beginTestTransaction(commands, config);
    log::traceOperation("Write linear record", [&commands, &record]() { commands.writeRecord(RECORD_FILE_NO, 0, record, COMM_MODE); });
    (void)commitAndVerifyTMV(commands, "Commit record write");

    beginTestTransaction(commands, config);
    log::traceOperation("Read latest linear record", [&commands, &record]()
                        {
                            requireEqual(commands.readRecords(RECORD_FILE_NO, 0, 1, COMM_MODE), record,
                                         "Latest record mismatch.");
                        });
    (void)commitAndVerifyTMV(commands, "Commit record read");

    log::pass("TMV verified for GetValue / Credit / Debit / WriteRecord / ReadRecords.");
}

void testTransactionMACCounter(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                               const TransactionTestApplication &config)
{
    log::section("TEST : TRANSACTION MAC COUNTER");

    configureTestTransactionMAC(commands, uid, config);

    const ByteVector first{0x01, 0x01, 0x01, 0x01};
    const ByteVector second{0x02, 0x02, 0x02, 0x02};

    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, first, "Write first payload");
    const auto firstTMC = commitAndVerifyTMV(commands, "Commit first transaction");

    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, second, "Write second payload");
    const auto secondTMC = commitAndVerifyTMV(commands, "Commit second transaction");

    // Each committed transaction gets a new counter : a replayed or reordered TMV is detectable
    require(secondTMC == firstTMC + 1, "TMC did not increase by one : " + std::to_string(firstTMC) + " then " +
                                           std::to_string(secondTMC) + ".");

    log::pass("TMC increases by one per committed transaction.");
}

void testAbortThenTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                 const TransactionTestApplication &config)
{
    log::section("TEST : ABORTED TRANSACTION THEN TRANSACTION MAC");

    configureTestTransactionMAC(commands, uid, config);

    // The aborted transaction must leave nothing in the host TMI, exactly like on the card
    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0xBA, 0xD0, 0xBA, 0xD0}, "Write payload to abort");
    abortTraced(commands);

    require(commands.getTransactionMACInput().empty(), "Abort did not clear the host side TMI.");

    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0x60, 0x0D, 0x60, 0x0D}, "Write payload to commit");
    (void)commitAndVerifyTMV(commands, "Commit after abort");

    log::pass("TMV verified for the transaction following an abort.");
}

// ==============================================
// Transaction lifecycle rules (card behavior and host side state must agree)
// ==============================================

namespace
{

const ByteVector BACKUP_BASELINE{0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8};
const ByteVector BACKUP_DISCARDED{0x0D, 0x15, 0xCA, 0x4D, 0xED, 0x0D, 0x15, 0xCA};

/** \brief Commits BACKUP_BASELINE in the backup file (verified transaction), so that discarded changes are detectable. */
void commitBackupBaseline(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    beginTestTransaction(commands, config);
    writeDataTraced(commands, BACKUP_FILE_NO, BACKUP_BASELINE, "Write backup file baseline");
    (void)commitAndVerifyTMV(commands, "Commit backup file baseline");
}


} // namespace

/** \brief Requires that operation throws a LibLogicalAccessException (CardException included). */
void requireRejectionReason(const std::string &description, const std::string &expectedReason,
                            const std::string &reason)
{
    // The reason is checked too : a rejection for another cause (integrity error, transport...) must not pass
    require(!reason.empty(), description + " : expected a rejection.");
    require(reason.find(expectedReason) != std::string::npos,
            description + " : rejected for an unexpected reason (" + reason + ").");
    log::info(description + " : rejected as expected (" + reason + ")");
}

void testRequiredReaderIDRefusesCommit(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                       const TransactionTestApplication &config)
{
    log::section("TEST : MISSING CommitReaderID REFUSED BEFORE CommitTransaction");

    configureTestTransactionMAC(commands, uid, config);
    require(commands.isTransactionReaderIDRequired(), "The CommitReaderID requirement was not configured.");

    const ByteVector payload{0x52, 0x45, 0x51, 0x44};
    writeDataTraced(commands, DATA_FILE_NO, payload, "Write without CommitReaderID");
    const auto tmi = commands.getTransactionMACInput();

    // Refused by the library : nothing is sent, the card transaction stays open
    requireRejected("CommitTransaction without CommitReaderID", REASON_READER_ID_MISSING,
                    [&commands]() { (void)commands.commitTransaction(true); });
    requireEqual(commands.getTransactionMACInput(), tmi, "The refused commit changed the host side TMI.");

    // The same transaction can still be completed
    (void)commitReaderIDTraced(commands);
    (void)commitAndVerifyTMV(commands, "Commit after the late CommitReaderID");

    log::pass("Missing CommitReaderID refused without affecting the transaction.");
}

void testCommitReaderIDAfterOperations(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                       const TransactionTestApplication &config)
{
    log::section("TEST : CommitReaderID AFTER OTHER OPERATIONS");

    configureTestTransactionMAC(commands, uid, config);

    // CommitReaderID is not required to be the first command : the card appends it to the TMI in order
    const ByteVector payload{0x0A, 0xF7, 0xE2, 0x00};
    writeDataTraced(commands, DATA_FILE_NO, payload, "Write before CommitReaderID");
    requireEqual(readDataTraced(commands, DATA_FILE_NO, payload, "Read before CommitReaderID"), payload,
                 "Read back mismatch.");
    (void)commitReaderIDTraced(commands);
    writeDataTraced(commands, DATA_FILE_NO, payload, "Write after CommitReaderID");

    (void)commitAndVerifyTMV(commands, "Commit with CommitReaderID in the middle");

    log::pass("TMV verified with CommitReaderID executed after other operations.");
}

void testFailedCommandAbortsTransaction(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                        const TransactionTestApplication &config)
{
    log::section("TEST : FAILED COMMAND ABORTS THE TRANSACTION");

    configureTestTransactionMAC(commands, uid, config);
    commitBackupBaseline(commands, config);

    // Staged change, then a command the card rejects (read beyond the end of the file)
    beginTestTransaction(commands, config);
    writeDataTraced(commands, BACKUP_FILE_NO, BACKUP_DISCARDED, "Stage backup file change");
    requireRejected("ReadData beyond the end of the file", REASON_BOUNDARY,
                    [&commands]() { (void)commands.readData(DATA_FILE_NO, 0, DATA_FILE_SIZE + RECORD_SIZE, COMM_MODE); });

    require(commands.getTransactionMACInput().empty(), "The failed command did not discard the host side TMI.");
    require(commands.isTransactionInputTrackingActive(), "Tracking must go on for the next transaction.");

    // A failed command also ends the card authentication
    log::traceOperation("Authenticate again after the failure",
                        [&commands, &config]() { commands.authenticateEV2First(APP_KEY_NO, createApplicationAuthKey(config)); });

    // New transaction : the staged change was discarded by the card, and only what follows is in the TMI
    beginTestTransaction(commands, config);
    requireEqual(readDataTraced(commands, BACKUP_FILE_NO, BACKUP_BASELINE, "Read backup file after the failure"),
                 BACKUP_BASELINE, "The card kept a change of the transaction aborted by the failed command.");
    (void)commitAndVerifyTMV(commands, "Commit the transaction following the failure");

    log::pass("Card and host both discarded the transaction of the failed command.");
}

void testAuthenticationDuringTransaction(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                         const TransactionTestApplication &config)
{
    log::section("TEST : AUTHENTICATION DURING A TRANSACTION");

    configureTestTransactionMAC(commands, uid, config);
    const auto key = createApplicationAuthKey(config);

    // Authentication neither starts, aborts nor commits a transaction, and is not part of the TMI
    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0xA0, 0x7E, 0x00, 0x01}, "Write before authentication");
    log::traceOperation("Authenticate again in the same transaction",
                        [&commands, &key]() { commands.authenticateEV2First(APP_KEY_NO, key); });
    writeDataTraced(commands, BACKUP_FILE_NO, ByteVector{0xA0, 0x7E, 0x00, 0x02}, "Write after authentication");

    (void)commitAndVerifyTMV(commands, "Commit across an authentication");

    log::pass("TMV verified for a transaction spanning an authentication.");
}

void testAbortWithNothingToAbort(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                 const TransactionTestApplication &config)
{
    log::section("TEST : AbortTransaction WITHOUT ANY CHANGE");

    configureTestTransactionMAC(commands, uid, config);

    // Nothing staged and an empty TMI : the card may answer 0x0C, which is not an error
    abortTraced(commands);
    require(commands.getTransactionMACInput().empty(), "Abort left a host side TMI.");

    // A 0x0C answer ends the card authentication : authenticate again before MAC protected commands
    log::traceOperation("Authenticate again after the empty abort",
                        [&commands, &config]() { commands.authenticateEV2First(APP_KEY_NO, createApplicationAuthKey(config)); });

    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0xAB, 0x00, 0x00, 0x0C}, "Write after the empty abort");
    (void)commitAndVerifyTMV(commands, "Commit after the empty abort");

    log::pass("Empty abort accepted, next transaction verified.");
}

void testCommitWithoutChanges(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                              const TransactionTestApplication &config)
{
    log::section("TEST : CommitTransaction WITHOUT ANY CHANGE (0x0C)");

    configureTestTransactionMAC(commands, uid, config);

    // No backup file change and an empty TMI : nothing to commit, no TMC / TMV
    const auto result = commitTraced(commands, true, "Commit an empty transaction");

    log::info(std::string("No changes reported : ") + (result.noChanges ? "YES" : "NO"));
    require(result.noChanges, "Expected the card to report that there was nothing to commit (0x0C).");
    require(result.type == CommitTransactionResult::Type::NoCredential, "An empty commit must not return a credential.");

    // A 0x0C answer ends the card authentication : authenticate again, then the card is in a usable transaction
    log::traceOperation("Authenticate again after the empty commit",
                        [&commands, &config]() { commands.authenticateEV2First(APP_KEY_NO, createApplicationAuthKey(config)); });
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0xC0, 0x00, 0x00, 0x0C}, "Write after the empty commit");
    (void)commitAndVerifyTMV(commands, "Commit after the empty commit");

    log::pass("Empty commit reported as such, next transaction verified.");
}

void testReselectionStartsNewTransaction(const ApplicationTestTarget &target)
{
    log::section("TEST : APPLICATION RESELECTION STARTS A NEW TRANSACTION");

    auto &commands = target.commands;

    configureTestTransactionMAC(commands, target.uid, target.config);
    commitBackupBaseline(commands, target.config);

    beginTestTransaction(commands, target.config);
    writeDataTraced(commands, BACKUP_FILE_NO, BACKUP_DISCARDED, "Stage backup file change");

    // Selecting the same application again aborts the transaction (card) and resets the host state
    target.reselect();
    require(!commands.isTransactionInputTrackingActive(), "Reselection did not reset the host transaction state.");
    require(commands.getTransactionMACInput().empty(), "Reselection left a host side TMI.");

    // Tracking is opt-in : it must be configured again for the new transaction
    configureTestTransactionMAC(commands, target.uid, target.config);
    beginTestTransaction(commands, target.config);
    requireEqual(readDataTraced(commands, BACKUP_FILE_NO, BACKUP_BASELINE, "Read backup file after reselection"),
                 BACKUP_BASELINE, "The card kept a change of the transaction aborted by the reselection.");
    (void)commitAndVerifyTMV(commands, "Commit the transaction following the reselection");

    log::pass("Reselection discarded the transaction on both sides.");
}


/** \brief Same commands in both modes : CommitReaderID (when required), GetValue, Credit, Debit, WriteData, ReadData. */
std::int32_t runTrackingIndependentTransaction(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config,
                                               const ByteVector &payload, const std::string &mode)
{
    // The card requires CommitReaderID whatever the host does : without tracking, the library does not limit it
    beginTestTransaction(commands, config);

    std::int32_t value = 0;
    log::traceOperation("Get value file (" + mode + ")", [&commands, &value]() { value = commands.getValue(VALUE_FILE_NO, COMM_MODE); });
    log::traceOperation("Credit value file (" + mode + ")", [&commands]() { commands.credit(VALUE_FILE_NO, 5, COMM_MODE); });
    log::traceOperation("Debit value file (" + mode + ")", [&commands]() { commands.debit(VALUE_FILE_NO, 3, COMM_MODE); });
    writeDataTraced(commands, BACKUP_FILE_NO, payload, "Write backup file (" + mode + ")");
    (void)readDataTraced(commands, DATA_FILE_NO, ByteVector(4, 0x00), "Read data file (" + mode + ")");
    return value;
}

void testTrackingDisabledThenEnabled(const ApplicationTestTarget &target)
{
    log::section("TEST : SAME TRANSACTIONS WITHOUT THEN WITH TRACKING");

    auto &commands = target.commands;
    const ByteVector untrackedPayload{0x55, 0x4E, 0x54, 0x52};
    const ByteVector trackedPayload{0x54, 0x52, 0x4B, 0x44};

    // Selection disables tracking : everything below runs without Transaction Management on the host
    target.reselect();
    require(!commands.isTransactionInputTrackingActive(), "Tracking must be disabled after the selection.");

    const auto before = runTrackingIndependentTransaction(commands, target.config, untrackedPayload, "untracked");
    require(commands.getTransactionMACInput().empty(), "A TMI was computed without tracking.");

    // The card computes its TMV anyway : the commit result is decoded, but the host cannot (and must not) verify it
    const auto untrackedResult = commitTraced(commands, true, "Commit without tracking");
    require(untrackedResult.type == CommitTransactionResult::Type::MAC, "The card did not return its TMV without host tracking.");
    const auto untrackedTMC = commands.decodeTransactionMACCounter(untrackedResult);
    log::info("Untracked commit : TMC " + std::to_string(untrackedTMC) + ", TMV " + toHex(untrackedResult.mac.tmv));
    require(commands.getTransactionMACInput().empty(), "A TMI was kept after an untracked commit.");
    requireRejected("Verify a TMV without tracking", "Transaction MAC has not been configured",
                    [&commands, &untrackedResult]() { (void)commands.verifyTransactionMAC(untrackedResult.mac); });

    // The commands really executed : the card committed the value change and the backup file
    beginTestTransaction(commands, target.config);
    std::int32_t after = 0;
    log::traceOperation("Get value file after the untracked commit", [&commands, &after]() { after = commands.getValue(VALUE_FILE_NO, COMM_MODE); });
    requireEqual(readDataTraced(commands, BACKUP_FILE_NO, untrackedPayload, "Read backup file after the untracked commit"),
                 untrackedPayload, "The untracked commit did not persist the backup file.");
    require(after == before + 2, "The untracked commit did not persist the value operations.");

    // A failed command without tracking : rejected cleanly, nothing computed, the card goes on after authentication
    requireRejected("ReadData beyond the end of the file (untracked)", REASON_BOUNDARY,
                    [&commands]() { (void)commands.readData(DATA_FILE_NO, 0, DATA_FILE_SIZE + RECORD_SIZE, COMM_MODE); });
    require(!commands.isTransactionInputTrackingActive(), "A failure must not enable tracking.");
    require(commands.getTransactionMACInput().empty(), "A TMI was computed for a failed untracked command.");
    log::traceOperation("Authenticate again after the failure",
                        [&commands, &target]() { commands.authenticateEV2First(APP_KEY_NO, createApplicationAuthKey(target.config)); });

    // Same commands with tracking : the host TMI must match what the card MACed.
    // The counter followed the untracked commit (the read-back transaction was aborted by the failure : not counted)
    configureTestTransactionMAC(commands, target.uid, target.config);
    (void)runTrackingIndependentTransaction(commands, target.config, trackedPayload, "tracked");
    const auto trackedTMC = commitAndVerifyTMV(commands, "Commit the same transaction with tracking");
    require(trackedTMC == untrackedTMC + 1, "The TMC did not follow the untracked commit (expected " +
                                               std::to_string(untrackedTMC + 1) + ", got " + std::to_string(trackedTMC) + ").");

    log::pass("Same commands work without tracking, and with tracking the host TMV matches the card.");
}


/** \brief Stages a value and backup file change, checks that out of range values are refused by the host before
 *         anything is sent, then goes on in the same transaction and session. Returns the value before the change. */
std::int32_t stageChangeAndCheckValueRange(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config,
                                           const ByteVector &payload, const std::string &mode)
{
    beginTestTransaction(commands, config);

    std::int32_t before = 0;
    log::traceOperation("Get value file (" + mode + ")", [&commands, &before]() { before = commands.getValue(VALUE_FILE_NO, COMM_MODE); });
    log::traceOperation("Credit value file (" + mode + ")", [&commands]() { commands.credit(VALUE_FILE_NO, 3, COMM_MODE); });
    writeDataTraced(commands, BACKUP_FILE_NO, payload, "Stage backup file change (" + mode + ")");
    const auto tmi = commands.getTransactionMACInput();

    // The card would reject these values (0x9E) and abort the transaction : the host refuses them first
    requireRejected("Credit 0x80000000 (" + mode + ")", REASON_VALUE_RANGE,
                    [&commands]() { commands.credit(VALUE_FILE_NO, 0x80000000U, COMM_MODE); });
    requireRejected("Debit 0xFFFFFFFF (" + mode + ")", REASON_VALUE_RANGE,
                    [&commands]() { commands.debit(VALUE_FILE_NO, 0xFFFFFFFFU, COMM_MODE); });
    requireRejected("LimitedCredit -1 (" + mode + ")", REASON_VALUE_RANGE,
                    [&commands]() { commands.limitedCredit(VALUE_FILE_NO, -1, COMM_MODE); });
    require(commands.getTransactionMACInput() == tmi, "A refused value changed the host TMI.");

    // Same transaction, same session : no new authentication
    log::traceOperation("Debit value file in the same session (" + mode + ")", [&commands]() { commands.debit(VALUE_FILE_NO, 1, COMM_MODE); });
    return before;
}

/** \brief Checks in a new transaction that the staged changes were committed, then closes it. */
void requireValueRangeChangesCommitted(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config,
                                       std::int32_t before, const ByteVector &payload, const std::string &mode)
{
    beginTestTransaction(commands, config);
    std::int32_t after = 0;
    log::traceOperation("Get value file after the commit (" + mode + ")", [&commands, &after]() { after = commands.getValue(VALUE_FILE_NO, COMM_MODE); });
    require(after == before + 2, "The transaction around the refused values was not committed (" + mode + ").");
    requireEqual(readDataTraced(commands, BACKUP_FILE_NO, payload, "Read backup file after the commit (" + mode + ")"),
                 payload, "The staged backup file change was lost (" + mode + ").");
    abortTraced(commands);
}

void testValueRangeRefusedBeforeSending(const ApplicationTestTarget &target)
{
    log::section("TEST : OUT OF RANGE VALUES REFUSED BEFORE SENDING");

    auto &commands = target.commands;

    // With tracking : the transaction goes on and its TMV still matches the card
    configureTestTransactionMAC(commands, target.uid, target.config);
    const ByteVector trackedPayload{0x52, 0x4E, 0x47, 0x54};
    const auto trackedBefore = stageChangeAndCheckValueRange(commands, target.config, trackedPayload, "tracked");
    (void)commitAndVerifyTMV(commands, "Commit around the refused values (tracked)");
    requireValueRangeChangesCommitted(commands, target.config, trackedBefore, trackedPayload, "tracked");

    // Without tracking : same refusal, the card transaction is kept as well
    target.reselect();
    require(!commands.isTransactionInputTrackingActive(), "Tracking must be disabled after the selection.");
    const ByteVector untrackedPayload{0x52, 0x4E, 0x47, 0x55};
    const auto untrackedBefore = stageChangeAndCheckValueRange(commands, target.config, untrackedPayload, "untracked");
    (void)commitTraced(commands, true, "Commit around the refused values (untracked)");
    requireValueRangeChangesCommitted(commands, target.config, untrackedBefore, untrackedPayload, "untracked");

    log::pass("Out of range values refused before sending, with and without tracking : transaction and session kept.");
}


/** \brief Runs one write + commit with the host configured by configure, returns whether the TMV verified. */
template <typename Configure>
bool commitWithHostConfiguration(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config,
                                 const Configure &configure, const std::string &description)
{
    log::traceOperation("Configure host : " + description, configure);
    if (config.readerIDRequired)
        commands.setTransactionReaderIDRequired(true);
    beginTestTransaction(commands, config);
    writeDataTraced(commands, BACKUP_FILE_NO, ByteVector{0x4E, 0x43, 0x00, 0x01}, "Write (" + description + ")");
    const auto result = commitTraced(commands, true, "Commit (" + description + ")");
    require(result.type == CommitTransactionResult::Type::MAC, description + " : CommitTransaction did not return a TMV.");
    return commands.verifyTransactionMAC(result.mac);
}

void testVerificationNegativeControls(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                      const TransactionTestApplication &config)
{
    log::section("TEST : TMV VERIFICATION NEGATIVE CONTROLS");

    // A genuine TMV must fail with any wrong host input : verification cannot succeed by chance
    auto wrongKey = createTransactionMACKey(config)->getData();
    wrongKey.back() ^= 0x01U;
    require(!commitWithHostConfiguration(commands, config, [&commands, &wrongKey, &uid]()
                                         { commands.configureTransactionMAC(wrongKey, uid, TMAC_FILE_NO); },
                                         "wrong Transaction MAC key"),
            "TMV verified with a wrong Transaction MAC key.");

    auto wrongUID = uid;
    wrongUID.back() ^= 0x01U;
    const auto key = createTransactionMACKey(config)->getData();
    require(!commitWithHostConfiguration(commands, config, [&commands, &key, &wrongUID]()
                                         { commands.configureTransactionMAC(key, wrongUID, TMAC_FILE_NO); },
                                         "wrong UID"),
            "TMV verified with a wrong UID.");

    // Positive control with the same steps : only the wrong input made the previous verifications fail
    require(commitWithHostConfiguration(commands, config, [&commands, &key, &uid]()
                                        { commands.configureTransactionMAC(key, uid, TMAC_FILE_NO); },
                                        "genuine configuration"),
            "TMV not verified with the genuine configuration.");

    log::pass("Wrong key and wrong UID rejected, genuine configuration verified.");
}

// ==============================================
// Communication modes and TMC limit
// ==============================================

DESFireAccessRights createTestSecureFileRights()
{
    // Key protected : the file communication mode (MAC / Full) applies, free access would force plain
    return DESFireAccessRights{AR_KEY0, AR_KEY0, AR_KEY0, AR_KEY0};
}

void createSecureBackupFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo, EncryptionMode mode)
{
    const auto rights = createTestSecureFileRights();
    log::traceOperation("Create backup data file " + std::to_string(fileNo) +
                            (mode == CM_MAC ? " (CommMode.MAC)" : " (CommMode.Full)"),
                        [&commands, &fileNo, &mode, &rights]()
                        { commands.createBackupFile(fileNo, mode, rights, DATA_FILE_SIZE, 0x0000, false); });
}

void testCommunicationModes(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                            const TransactionTestApplication &config)
{
    log::section("TEST : TRANSACTION MAC WITH CommMode.MAC AND CommMode.Full FILES");

    configureTestTransactionMAC(commands, uid, config);

    // The TMI holds the plain data whatever the communication mode : secure messaging must not leak into it
    const ByteVector macPayload{0x4D, 0x41, 0x43, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    const ByteVector fullPayload{0x46, 0x55, 0x4C, 0x4C, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x01,
                                 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09};

    beginTestTransaction(commands, config);
    log::traceOperation("Write CommMode.MAC file", [&commands, &macPayload]()
                        { commands.writeData(MAC_FILE_NO, 0, macPayload, CM_MAC); });
    log::traceOperation("Write CommMode.Full file", [&commands, &fullPayload]()
                        { commands.writeData(FULL_FILE_NO, 0, fullPayload, CM_ENCRYPT); });
    (void)commitAndVerifyTMV(commands, "Commit MAC / Full writes");

    beginTestTransaction(commands, config);
    log::traceOperation("Read CommMode.MAC file", [&commands, &macPayload]()
                        {
                            requireEqual(commands.readData(MAC_FILE_NO, 0, checkedLength(macPayload), CM_MAC), macPayload,
                                         "CommMode.MAC read back mismatch.");
                        });
    log::traceOperation("Read CommMode.Full file", [&commands, &fullPayload]()
                        {
                            requireEqual(commands.readData(FULL_FILE_NO, 0, checkedLength(fullPayload), CM_ENCRYPT),
                                         fullPayload, "CommMode.Full read back mismatch.");
                        });
    (void)commitAndVerifyTMV(commands, "Commit MAC / Full reads");

    // The same operations in plain mode give the same TMI layout : check one mixed transaction too
    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, macPayload, "Write plain file");
    log::traceOperation("Write CommMode.Full file", [&commands, &macPayload]()
                        { commands.writeData(FULL_FILE_NO, 0, macPayload, CM_ENCRYPT); });
    (void)commitAndVerifyTMV(commands, "Commit mixed plain / Full transaction");

    log::pass("TMV verified for CommMode.MAC, CommMode.Full and mixed transactions.");
}

void testTMCLimit(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config)
{
    log::section("TEST : TMC LIMIT REACHED");

    auto *ev3Commands = dynamic_cast<logicalaccess::DESFireEV3ISO7816Commands *>(&commands);
    if (ev3Commands == nullptr)
    {
        log::info("TMCLimit through ChangeFileSettings is only implemented for DESFire EV3 / DUOX : skipped.");
        log::pass("Not applicable.");
        return;
    }

    configureTestTransactionMAC(commands, uid, config);

    beginTestTransaction(commands, config);
    writeDataTraced(commands, BACKUP_FILE_NO, ByteVector{0x71, 0x6C, 0x00, 0x01}, "Write before setting the limit");
    const auto tmc = commitAndVerifyTMV(commands, "Commit before setting the limit");

    // One more commit is allowed, then the stored TMC equals the limit
    const auto limit = tmc + 1;
    const auto tmRights = createTestTransactionMACFileRights(config.readerIDRequired);
    // The test Transaction MAC files have a free Change access right : the command goes in plain
    log::traceOperation("Set TMCLimit to " + std::to_string(limit), [ev3Commands, &limit, &tmRights]()
                        {
                            ev3Commands->changeFileSettings(TMAC_FILE_NO, COMM_MODE, {tmRights}, false, limit, false,
                                                            false, false, false, false, tmRights, 0, 0, 0, 0, 0, 0, 0,
                                                            0, true);
                        });

    // No new authentication : the next (MAC protected) commit also checks the plain command kept the session

    // Enabling TMCLimit aborted the transaction
    require(commands.getTransactionMACInput().empty(), "Enabling TMCLimit did not discard the host side TMI.");

    beginTestTransaction(commands, config);
    writeDataTraced(commands, BACKUP_FILE_NO, ByteVector{0x71, 0x6C, 0x00, 0x02}, "Write up to the limit");
    const auto lastTMC = commitAndVerifyTMV(commands, "Commit reaching the limit");
    require(lastTMC == limit, "Unexpected TMC at the limit : " + std::to_string(lastTMC));

    beginTestTransaction(commands, config);
    writeDataTraced(commands, BACKUP_FILE_NO, ByteVector{0x71, 0x6C, 0x00, 0x03}, "Write beyond the limit");
    requireRejected("CommitTransaction with the TMC limit reached", REASON_NOT_ALLOWED,
                    [&commands]() { (void)commands.commitTransaction(true); });

    // The rejected commit is not considered committed, the previous one stays verifiable
    require(commands.getTransactionMACInput().empty(), "The rejected commit left a host side TMI.");
    require(commands.isTransactionInputTrackingActive(), "Tracking must stay configured.");

    // The card really refused it : the staged write was rolled back, the value committed at the limit remains
    const ByteVector committedAtLimit{0x71, 0x6C, 0x00, 0x02};
    requireEqual(readDataTraced(commands, BACKUP_FILE_NO, committedAtLimit, "Read the backup file after the refusal"),
                 committedAtLimit, "The write beyond the TMC limit was committed.");

    log::pass("TMC limit enforced by the card, rejected commit not taken as committed.");
}


/** \brief Registers the transaction tests of one test application (setup first : later tests depend on its files). */
void addApplicationTransactionTests(TestSuite &suite, const ApplicationTestTarget &target)
{
    const std::string prefix = std::string("[") + target.config.name + "] ";

    suite.add(prefix + "Application setup and file provisioning", [target]() { target.setup(); });
    suite.add(prefix + "GetFileSettings : all file types", [target]() { testAllFileSettings(target.commands); });
    suite.add(prefix + "Standard data file", [target]() { testStandardDataFile(target.commands, target.config); });
    suite.add(prefix + "Backup file commit", [target]() { testBackupCommit(target.commands, target.config); });
    suite.add(prefix + "Transaction abort", [target]() { testAbort(target.commands, target.config); });
    suite.add(prefix + "Value file", [target]() { testValueFile(target.commands, target.config); });
    suite.add(prefix + "Linear record file", [target]() { testRecordFile(target.commands, target.config); });

    if (target.config.readerIDRequired)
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

    // Follow the Reader ID policy through beginTestTransaction()
    suite.add(prefix + "Transaction MAC with value and record operations",
              [target]() { testValueAndRecordTransactionMAC(target.commands, target.uid, target.config); });
    suite.add(prefix + "Transaction MAC counter",
              [target]() { testTransactionMACCounter(target.commands, target.uid, target.config); });
    suite.add(prefix + "Aborted transaction then Transaction MAC",
              [target]() { testAbortThenTransactionMAC(target.commands, target.uid, target.config); });

    // Transaction lifecycle rules, checked against the card itself
    if (target.config.readerIDRequired)
    {
        suite.add(prefix + "Missing CommitReaderID refused before CommitTransaction",
                  [target]() { testRequiredReaderIDRefusesCommit(target.commands, target.uid, target.config); });
        suite.add(prefix + "CommitReaderID after other operations",
                  [target]() { testCommitReaderIDAfterOperations(target.commands, target.uid, target.config); });
    }
    else
    {
        suite.add(prefix + "CommitTransaction without any change (0x0C)",
                  [target]() { testCommitWithoutChanges(target.commands, target.uid, target.config); });
    }
    suite.add(prefix + "AbortTransaction without any change",
              [target]() { testAbortWithNothingToAbort(target.commands, target.uid, target.config); });
    suite.add(prefix + "Failed command aborts the transaction",
              [target]() { testFailedCommandAbortsTransaction(target.commands, target.uid, target.config); });
    suite.add(prefix + "Authentication during a transaction",
              [target]() { testAuthenticationDuringTransaction(target.commands, target.uid, target.config); });
    suite.add(prefix + "Application reselection starts a new transaction",
              [target]() { testReselectionStartsNewTransaction(target); });
    suite.add(prefix + "Same transactions without then with tracking",
              [target]() { testTrackingDisabledThenEnabled(target); });
    suite.add(prefix + "Out of range values refused before sending",
              [target]() { testValueRangeRefusedBeforeSending(target); });
    suite.add(prefix + "TMV verification negative controls",
              [target]() { testVerificationNegativeControls(target.commands, target.uid, target.config); });
    suite.add(prefix + "Transaction MAC with CommMode.MAC and CommMode.Full files",
              [target]() { testCommunicationModes(target.commands, target.uid, target.config); });
}


void provisionTransactionFiles(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config)
{
    createDataFile(commands, DATA_FILE_NO);
    createBackupFile(commands, BACKUP_FILE_NO);
    createValueFile(commands, VALUE_FILE_NO);
    createRecordFile(commands, RECORD_FILE_NO);
    createTransactionMACFile(commands, config);
    createSecureBackupFile(commands, MAC_FILE_NO, CM_MAC);
    createSecureBackupFile(commands, FULL_FILE_NO, CM_ENCRYPT);
}

} // namespace transactiontest
} // namespace basic_test

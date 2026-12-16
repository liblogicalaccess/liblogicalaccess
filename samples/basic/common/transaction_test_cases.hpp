/**
 * \file transaction_test_cases.hpp
 * \brief Real card Transaction Management test cases shared by the DESFire EV2 / EV3 and DUOX suites.
 *
 * Card independent : every test only uses DESFireEV2ISO7816Commands (DESFire EV2, EV3 and DUOX command objects).
 * Card specific parts (card detection, PICC / application management, Transaction Signature) stay in the suites.
 *
 * Every test application holds the same files (provisionTransactionFiles()) :
 *   standard data, backup, value, linear record, Transaction MAC file, and two key protected backup files
 *   in CommMode.MAC and CommMode.Full.
 */

#pragma once

#include <common/test_runner.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace basic_test
{
namespace transactiontest
{

using logicalaccess::CommitTransactionResult;
using logicalaccess::DESFireAccessRights;
using logicalaccess::DESFireEV2ISO7816Commands;
using logicalaccess::DESFireKey;
using logicalaccess::DESFireKeyType;
using logicalaccess::EncryptionMode;
using logicalaccess::LibLogicalAccessException;

// ----------------------------------------
// Test application layout (identical on every card)
// ----------------------------------------

constexpr std::uint8_t APP_KEY_NO = 0;

constexpr std::uint8_t DATA_FILE_NO   = 1;
constexpr std::uint8_t BACKUP_FILE_NO = 2;
constexpr std::uint8_t VALUE_FILE_NO  = 3;
constexpr std::uint8_t RECORD_FILE_NO = 4;
constexpr std::uint8_t TMAC_FILE_NO   = 5;
constexpr std::uint8_t MAC_FILE_NO    = 6; // Backup file, CommMode.MAC, key protected
constexpr std::uint8_t FULL_FILE_NO   = 7; // Backup file, CommMode.Full, key protected

constexpr unsigned int DATA_FILE_SIZE  = 64;
constexpr unsigned int RECORD_SIZE     = 16;
constexpr unsigned int RECORD_CAPACITY = 4;

// Verify the required modes against the card and library implementation
constexpr EncryptionMode COMM_MODE = EncryptionMode::CM_PLAIN;

constexpr std::size_t TMRI_SIZE = 16;

/**
 * \brief One test application : keys and Transaction MAC file behavior.
 */
struct TransactionTestApplication
{
    const char *name;
    std::uint32_t aid;
    DESFireKeyType keyType;
    const char *authenticationKeyHex;
    const char *transactionMACKeyHex;
    /** \brief Whether the Transaction MAC file requires CommitReaderID before CommitTransaction */
    bool readerIDRequired;
};

/**
 * \brief Objects shared by the transaction tests of one test application.
 *
 * Non-owning : every referenced object outlives TestSuite::run(). Captured by value by the test lambdas,
 * so that no lambda captures a local by reference.
 */
struct ApplicationTestTarget
{
    /** \brief Card specific : creates the application, authenticates and calls provisionTransactionFiles() */
    std::function<void()> setup;
    /** \brief Card specific : selects the (existing) application again and authenticates */
    std::function<void()> reselect;
    DESFireEV2ISO7816Commands &commands;
    const ByteVector &uid;
    const TransactionTestApplication &config;
};

// ----------------------------------------
// Helpers, file provisioning and test cases
// ----------------------------------------

std::uint32_t decodeU24(const unsigned char value[3]);
unsigned int checkedLength(const ByteVector &data);
void writeDataTraced(DESFireEV2ISO7816Commands &commands, unsigned char fileNo, const ByteVector &data, const std::string &description);
ByteVector readDataTraced(DESFireEV2ISO7816Commands &commands, unsigned char fileNo, const ByteVector &expected, const std::string &description);
CommitTransactionResult commitTraced(DESFireEV2ISO7816Commands &commands, bool returnTmac, const std::string &description);
void abortTraced(DESFireEV2ISO7816Commands &commands);
ByteVector createTestReaderID();
ByteVector commitReaderIDTraced(DESFireEV2ISO7816Commands &commands);
void beginTestTransaction(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
DESFireAccessRights createTestDataFileRights();
DESFireAccessRights createTestValueFileRights();
DESFireAccessRights createTestRecordFileRights();
DESFireAccessRights createTestTransactionMACFileRights(bool readerIDRequired);
std::shared_ptr<DESFireKey> createApplicationAuthKey(const TransactionTestApplication &config);
std::shared_ptr<DESFireKey> createTransactionMACKey(const TransactionTestApplication &config);
void createDataFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo);
void createBackupFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo);
void createValueFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo);
void createRecordFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo);
void createTransactionMACFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
void configureTestTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testAllFileSettings(DESFireEV2ISO7816Commands &commands);
void testStandardDataFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
void testBackupCommit(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
void testAbort(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
void testValueFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
void testRecordFile(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);
void testTMVWithoutReaderID(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testTMVReturned(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testMultipleTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
std::uint32_t commitAndVerifyTMV(DESFireEV2ISO7816Commands &commands, const std::string &description);
void testValueAndRecordTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testTransactionMACCounter(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testAbortThenTransactionMAC(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testRequiredReaderIDRefusesCommit(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testCommitReaderIDAfterOperations(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testFailedCommandAbortsTransaction(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testAuthenticationDuringTransaction(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testAbortWithNothingToAbort(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testCommitWithoutChanges(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
void testReselectionStartsNewTransaction(const ApplicationTestTarget &target);
void testTrackingDisabledThenEnabled(const ApplicationTestTarget &target);
void testValueRangeRefusedBeforeSending(const ApplicationTestTarget &target);
DESFireAccessRights createTestSecureFileRights();
void createSecureBackupFile(DESFireEV2ISO7816Commands &commands, std::uint8_t fileNo, EncryptionMode mode);
void testVerificationNegativeControls(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                      const TransactionTestApplication &config);
void testCommunicationModes(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);
/** \brief Sets a TMC limit : the application cannot commit anymore afterwards. Register it last for an application. */
void testTMCLimit(DESFireEV2ISO7816Commands &commands, const ByteVector &uid, const TransactionTestApplication &config);

// Expected rejection reasons (fragments of the library error messages)
constexpr const char *REASON_READER_ID_MISSING  = "requires CommitReaderID before CommitTransaction";
constexpr const char *REASON_NOT_ALLOWED        = "Current configuration / status does not allow the requested command";
constexpr const char *REASON_BOUNDARY           = "beyond the file's/record's limits";
constexpr const char *REASON_VALUE_RANGE        = "must be between 0x00000000 and 0x7FFFFFFF";

/** \brief Requires reason (the message of the caught exception, empty if none) to contain expectedReason. */
void requireRejectionReason(const std::string &description, const std::string &expectedReason,
                            const std::string &reason);

/** \brief Requires operation to throw a LibLogicalAccessException whose message contains expectedReason. */
template <typename Operation>
void requireRejected(const std::string &description, const std::string &expectedReason, const Operation &operation)
{
    std::string reason;
    try
    {
        operation();
    }
    catch (const LibLogicalAccessException &e)
    {
        reason = e.what();
    }
    requireRejectionReason(description, expectedReason, reason);
}
void addApplicationTransactionTests(TestSuite &suite, const ApplicationTestTarget &target);
void provisionTransactionFiles(DESFireEV2ISO7816Commands &commands, const TransactionTestApplication &config);

} // namespace transactiontest
} // namespace basic_test

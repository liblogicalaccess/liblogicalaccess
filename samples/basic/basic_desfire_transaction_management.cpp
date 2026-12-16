/**
 * \file basic_desfire_transaction_management.cpp
 * \brief Real card DESFire EV2 / EV3 transaction management integration tests.
 *
 * Same transaction test cases as the DUOX suite (common/transaction_test_cases.hpp), with the EV2 / EV3 differences :
 *  - Transaction MAC only : no Transaction Signature (TSV)
 *  - AES-128 Transaction MAC key only (no AES-256)
 *  - Transaction MAC UID : 7 bytes on EV2 ; 4, 7 or 10 bytes on EV3
 *  - Both Transaction MAC file behaviors are tested, with and without CommitReaderID
 *  - The UID used for the Transaction MAC is the real UID read from the card (GetCardUID),
 *    so that cards configured with a random ID are supported
 *
 * SAFETY :
 *  - The card is erased at launch (EraseCard by default), only the test applications are created / deleted
 *  - Protected (pre-provisioned) applications are never modified and forbid a full PICC erase
 *  - The PICC Master Key and application keys are never changed
 *  - An ambiguous commit is never retried automatically
 *
 * IMPORTANT :
 *  - Use a dedicated test card
 *  - Confirm the PICC Master Key (common/desfire_test_card.hpp : factory DES key by default) matches the card
 *  - Confirm the selected AIDs are reserved for this test
 */

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>

#include <common/desfire_test_card.hpp>
#include <common/test_assert.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_reader.hpp>
#include <common/test_runner.hpp>
#include <common/transaction_test_cases.hpp>

using namespace logicalaccess;
using namespace basic_test;
using namespace basic_test::transactiontest;

namespace
{

// ==============================================
// Configuration
// ==============================================

// EraseCard : full PICC erase (refused when a protected application is present). DeleteApplication does not release
// NV memory, only a full erase does : without it, repeated runs exhaust the card NV memory.
// Change to DeleteTestApplications to preserve unrelated card applications
constexpr desfiretest::CardPreparationMode CARD_PREPARATION_MODE = desfiretest::CardPreparationMode::EraseCard;

// Reserve these AIDs exclusively for this test
constexpr std::uint32_t READER_ID_TEST_APPLICATION_AID    = 0x12345A;
constexpr std::uint32_t NO_READER_ID_TEST_APPLICATION_AID = 0x12345B;

// Test keys must match the keys provisioned on the dedicated test card
constexpr char TEST_AES128_AUTH_KEY_HEX[] = "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

// A different Transaction MAC key per application : a TMV verified with the wrong application key would fail
constexpr char TEST_READER_ID_TMAC_KEY_HEX[]    = "10 11 12 13 14 15 16 17 18 19 1A 1B 1C 1D 1E 1F";
constexpr char TEST_NO_READER_ID_TMAC_KEY_HEX[] = "20 21 22 23 24 25 26 27 28 29 2A 2B 2C 2D 2E 2F";

// EV2 / EV3 : AES-128 application keys and Transaction MAC keys only
constexpr TransactionTestApplication READER_ID_TEST_CONFIG{"AES-128 / CommitReaderID", READER_ID_TEST_APPLICATION_AID,
                                                           DF_KEY_AES, TEST_AES128_AUTH_KEY_HEX,
                                                           TEST_READER_ID_TMAC_KEY_HEX, true};

constexpr TransactionTestApplication NO_READER_ID_TEST_CONFIG{"AES-128 / no CommitReaderID",
                                                              NO_READER_ID_TEST_APPLICATION_AID, DF_KEY_AES,
                                                              TEST_AES128_AUTH_KEY_HEX, TEST_NO_READER_ID_TMAC_KEY_HEX,
                                                              false};

desfiretest::DESFireCardConfiguration createCardConfiguration()
{
    desfiretest::DESFireCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{READER_ID_TEST_CONFIG.name, READER_ID_TEST_CONFIG.aid},
                                      {NO_READER_ID_TEST_CONFIG.name, NO_READER_ID_TEST_CONFIG.aid}};
    // PICC Master Key : shared default of DESFireCardConfiguration (common/desfire_test_card.hpp)
    return configuration;
}

// ==============================================
// Application setup
// ==============================================

/**
 * \brief Creates the application, authenticates, reads the real UID and provisions the transaction test files.
 *
 * The real UID is required by the Transaction MAC session keys : the anti-collision UID is random on a card
 * configured with a random ID.
 */
void setupApplication(desfiretest::DESFireTestCard &card, const TransactionTestApplication &config, ByteVector &uid)
{
    auto &commands = *card.commands();

    log::section(std::string("TEST : ") + config.name + " APPLICATION SETUP");
    log::field("Application AID", formatAid(config.aid));
    log::field("CommitReaderID", config.readerIDRequired ? "REQUIRED" : "NOT REQUIRED");

    card.createApplication(config.aid, config.keyType);
    card.authenticateApplication(config.aid, APP_KEY_NO, createApplicationAuthKey(config));

    log::traceOperation("Read the real card UID", [&commands, &uid]() { uid = commands.getCardUID(); });
    log::field("Real UID", toHex(uid) + " (" + std::to_string(uid.size()) + " bytes)");

    provisionTransactionFiles(commands, config);

    log::pass(std::string(config.name) + " application created, authenticated and provisioned.");
}

// ==============================================
// EV2 / EV3 specific checks
// ==============================================

/**
 * \brief The host side Transaction MAC rules of the command object of this card : AES-128 key only,
 *        UID of 7 bytes (EV2) or 4, 7 or 10 bytes (EV3). No card command is sent.
 */
void testTransactionMACConfigurationRules(desfiretest::DESFireTestCard &card, const ByteVector &uid)
{
    log::section("TEST : TRANSACTION MAC CONFIGURATION RULES");

    auto &commands    = *card.commands();
    const bool isEV3  = card.generation() == desfiretest::DESFireGeneration::EV3;
    const auto config = READER_ID_TEST_CONFIG;
    const auto key    = createTransactionMACKey(config)->getData();

    const auto accepted = [&commands, &key](const ByteVector &testUID) {
        try
        {
            commands.configureTransactionMAC(key, testUID, TMAC_FILE_NO);
            return true;
        }
        catch (const LibLogicalAccessException &)
        {
            return false;
        }
    };

    require(accepted(uid), "The real card UID was rejected by the Transaction MAC configuration.");

    require(!accepted(ByteVector(8, 0x04)), "An 8 byte UID was accepted.");
    require(accepted(ByteVector(7, 0x04)), "A 7 byte UID was rejected.");
    require(accepted(ByteVector(4, 0x04)) == isEV3, isEV3 ? "EV3 rejected a 4 byte UID." : "EV2 accepted a 4 byte UID.");
    require(accepted(ByteVector(10, 0x04)) == isEV3, isEV3 ? "EV3 rejected a 10 byte UID." : "EV2 accepted a 10 byte UID.");

    bool aes256Rejected = false;
    try
    {
        commands.configureTransactionMAC(ByteVector(32, 0x00), uid, TMAC_FILE_NO);
    }
    catch (const LibLogicalAccessException &)
    {
        aes256Rejected = true;
    }
    require(aes256Rejected, "An AES-256 Transaction MAC key was accepted on DESFire EV2 / EV3.");

    log::pass(std::string(desfiretest::generationName(card.generation())) +
              " Transaction MAC rules : AES-128 key, UID of " + (isEV3 ? "4, 7 or 10" : "7") + " bytes.");
}

/** \brief A CommitTransaction never returns a Transaction Signature on EV2 / EV3. */
void testNoTransactionSignature(DESFireEV2ISO7816Commands &commands, const ByteVector &uid,
                                const TransactionTestApplication &config)
{
    log::section("TEST : NO TRANSACTION SIGNATURE ON DESFIRE EV2 / EV3");

    configureTestTransactionMAC(commands, uid, config);

    beginTestTransaction(commands, config);
    writeDataTraced(commands, DATA_FILE_NO, ByteVector{0x55, 0xAA, 0x55, 0xAA}, "Write payload");

    const auto result = commitTraced(commands, true, "Commit with credential requested");

    require(result.type == CommitTransactionResult::Type::MAC, "CommitTransaction did not return a Transaction MAC.");
    require(commands.verifyTransactionMAC(result.mac), "TMV does not match the host side TMI.");

    log::pass("CommitTransaction returned a verifiable Transaction MAC (no TSV).");
}

// ==============================================
// Complete integration test
// ==============================================

/** \brief Runs the transaction management suite on the two test applications (deleted at the end, even on failure). */
int runTransactionManagementTest(const std::shared_ptr<Chip> &chip)
{
    desfiretest::DESFireTestCard card(chip, createCardConfiguration());

    card.printSafetyPolicy({{"Application keys", "NEVER CHANGED"},
                            {"Ambiguous commit", "NEVER RETRIED"},
                            {"Transaction MAC", "AES-128, with and without CommitReaderID"}});

    card.prepare();

    auto &commands = *card.commands();

    // Owns the test applications from the first creation : deleted at the end, even on failure
    desfiretest::TestApplicationCleanup cleanup(card, {READER_ID_TEST_CONFIG.aid, NO_READER_ID_TEST_CONFIG.aid}, false);

    TestSuite suite(std::string(desfiretest::generationName(card.generation())) + " TRANSACTION MANAGEMENT");

    // Each test relies on the application / files / transaction state left by the previous ones
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.beforeEach = [&cleanup]() { cleanup.arm(); };
    hooks.afterAll   = [&cleanup]() { cleanup.cleanup(); };
    suite.setHooks(hooks);

    // Real UID, read by each application setup (identical for both applications)
    ByteVector uid;

    for (const auto *config : {&READER_ID_TEST_CONFIG, &NO_READER_ID_TEST_CONFIG})
    {
        addApplicationTransactionTests(suite, ApplicationTestTarget{
            [&card, config, &uid]() { setupApplication(card, *config, uid); },
            [&card, config]() { card.authenticateApplication(config->aid, APP_KEY_NO, createApplicationAuthKey(*config)); },
            commands, uid, *config});

        suite.add(std::string("[") + config->name + "] No Transaction Signature",
                  [&commands, &uid, config]() { testNoTransactionSignature(commands, uid, *config); });
    }

    // The last application stays selected : it cannot commit anymore afterwards
    suite.add(std::string("[") + NO_READER_ID_TEST_CONFIG.name + "] TMC limit reached",
              [&commands, &uid]() { testTMCLimit(commands, uid, NO_READER_ID_TEST_CONFIG); });

    // Host side only : run last, it leaves an arbitrary Transaction MAC configuration
    suite.add("[Host] Transaction MAC configuration rules",
              [&card, &uid]() { testTransactionMACConfigurationRules(card, uid); });

    return suite.run();
}

} // namespace

// ==============================================
// Main
// ==============================================

int main()
{
    log::banner("DESFIRE EV2 / EV3 REAL CARD TRANSACTION MANAGEMENT TEST");

    try
    {
        if (CARD_PREPARATION_MODE == desfiretest::CardPreparationMode::EraseCard)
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

        if (!desfiretest::isDESFireEV2OrEV3(session.chip()))
        {
            log::info("Card is not a DESFire EV2 / EV3 card (" + session.chip()->getCardType() +
                      "). Nothing will be modified.");
            return EXIT_SUCCESS;
        }

        log::info(std::string("Card is a ") + desfiretest::generationName(desfiretest::generationOf(session.chip())) +
                  " card.");

        // The cleanup owns the test applications after their creation
        return runTransactionManagementTest(session.chip());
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

/**
 * \file basic_duox_aes_authentication.cpp
 * \brief Integration tests for DUOX AES-128 and AES-256 application authentication.
 *
 * Creates dedicated test applications on a DUOX card, verifies their configured key type
 * and authenticates using the corresponding application key.
 *
 * The test uses the PICC master key only for application lifecycle operations.
 * By default the card is erased before testing to ensure that deleted applications don't leave allocated NV memory behind,
 * unless a protected (pre-provisioned) application is present : only the test applications are then deleted.
 *
 * Only DUOX_TEST_AES128_APPLICATION_AID and DUOX_TEST_AES256_APPLICATION_AID are created and deleted by the test.
 * The PICC master key and all application keys are left unchanged.
 */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <logicalaccess/bufferhelper.hpp>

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
 * ==============================================
 * DUOX AES authentication test
 * ==============================================
 *
 * Purpose
 * -------
 * This test verifies :
 *
 *  1. PICC-level AES-128 authentication.
 *  2. Creation of a dedicated AES-128 application.
 *  3. AES-128 application authentication.
 *  4. Creation of a dedicated AES-256 application.
 *  5. AES-256 application authentication.
 *
 * The test does NOT exercise :
 *
 *  - ChangeKey()
 *  - ChangeKeyEV2()
 *  - ECC
 *  - CA Root Keys
 *  - ManageKeyPair()
 *  - Key sets
 *  - SetConfiguration()
 *  - RollKeySet()
 *  - InitializeKeySet()
 * 
 * Card preparation
 * ---------------
 * CARD_PREPARATION_MODE is deliberately set to EraseCard.
 *
 * Deleting an application does not necessarily release its allocated
 * NV-memory. The test therefore performs a full PICC erase before creating
 * the test applications in order to obtain a known, clean NV-memory baseline.
 *
 * WARNING :
 *  EraseCard is destructive and removes ALL applications and files from the card.
 *  This test must therefore only be executed against a dedicated test card.
 *
 * Safety model
 * ------------
 *  - The PICC Master Key is used only for authentication.
 *  - The PICC Master Key is never modified.
 *  - Two dedicated test applications are created :
 *        DUOX_TEST_AES128_APPLICATION_AID
 *        DUOX_TEST_AES256_APPLICATION_AID
 *  - Only these two applications are deleted by the test's RAII cleanup.
 *  - No ChangeKey operation is performed.
 *  - No existing application is intentionally preserved because the test deliberately starts with a full PICC erase.
 *
 * Keys
 * ----
 *  - PICC Master Key : AES-128
 *  - AES-128 application key 0 : AES-128
 *  - AES-256 application key 0 : AES-256
 *
 * ==============================================
 */

// ==============================================
// Configuration
// ==============================================

using namespace basic_test;

namespace
{

using duoxtest::PICC_LEVEL_AID;

constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

// Dedicated test applications. These applications must never be provisioned for any other purpose
constexpr std::uint32_t DUOX_TEST_AES128_APPLICATION_AID = 0x123455;
constexpr std::uint32_t DUOX_TEST_AES256_APPLICATION_AID = 0x123456;

// PICC Master Key number
constexpr std::uint8_t PICC_MASTER_KEY_NO = duoxtest::DEFAULT_PICC_MASTER_KEY_NO;

// Application authentication key number
constexpr std::uint8_t TEST_APPLICATION_AUTH_KEY_NO = 0;

// GetKeySettings MaxNoOfKeys byte : bits 7..6 = key type (DESFireKeyType values)
// DF_KEY_AES = AES-128 (0x80), DF_KEY_AES256 = AES-256 (0xC0)
constexpr std::uint8_t AES128_KEY_TYPE = logicalaccess::DF_KEY_AES;
constexpr std::uint8_t AES256_KEY_TYPE = logicalaccess::DF_KEY_AES256;

// ==============================================
// Test keys
// ==============================================

const ByteVector TEST_AES128_AUTH_KEY_VALUE(16, 0x00);
const ByteVector TEST_AES256_AUTH_KEY_VALUE(32, 0x00);

// ==============================================
// Keys
// ==============================================

std::shared_ptr<logicalaccess::DESFireKey> createTestAES128ApplicationKey()
{
    require(TEST_AES128_AUTH_KEY_VALUE.size() == 16,
        "Internal test error : AES-128 authentication key must contain exactly 16 bytes.");

    auto key = std::make_shared<logicalaccess::DESFireKey>();

    key->setKeyType(logicalaccess::DF_KEY_AES);
    key->fromString(logicalaccess::BufferHelper::getHex(TEST_AES128_AUTH_KEY_VALUE));

    require(key->getLength() == 16, "Internal test error : DESFireKey did not retain the expected AES-128 key length.");

    return key;
}

std::shared_ptr<logicalaccess::DESFireKey> createTestAES256ApplicationKey()
{
    require(TEST_AES256_AUTH_KEY_VALUE.size() == 32,
        "Internal test error : AES-256 authentication key must contain exactly 32 bytes.");

    auto key = std::make_shared<logicalaccess::DESFireKey>();

    key->setKeyType(logicalaccess::DF_KEY_AES256); // The actual AES-256 size is represented by the 32-byte key material
    key->fromString(logicalaccess::BufferHelper::getHex(TEST_AES256_AUTH_KEY_VALUE));
    require(key->getLength() == 32, "Internal test error : DESFireKey did not retain the expected AES-256 key length.");

    return key;
}
// ==============================================
// DUOX test context
// ==============================================

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{"AES-128", DUOX_TEST_AES128_APPLICATION_AID},
                                      {"AES-256", DUOX_TEST_AES256_APPLICATION_AID}};
    // Test PICC Master Key (AES-128) : must match the actual key provisioned on the test card
    return configuration;
}

class DUOXTestContext : public duoxtest::DUOXTestCard
{
  public:
    explicit DUOXTestContext(const std::shared_ptr<logicalaccess::Chip> &chip)
        : DUOXTestCard(chip, createCardConfiguration())
    {
    }

    void authenticateApplication(const std::uint32_t aid, const std::shared_ptr<logicalaccess::DESFireKey> &key,
                                 const char *description)
    {
        log::info(std::string("Authenticating with the ") + description + " application key.");
        DUOXTestCard::authenticateApplication(aid, TEST_APPLICATION_AUTH_KEY_NO, key);
        assertApplicationAuthentication(aid);
    }

    void assertApplicationAuthentication(const std::uint32_t expectedAid) const
    {
        const auto state = crypto();

        require(state->d_currentAid == expectedAid,
                "Authentication succeeded but the current AID is unexpected.");

        require(state->d_auth_method == logicalaccess::CryptoMethod::CM_DUOX,
                "Authentication succeeded but the resulting authentication method is not DUOX.");

        require(state->d_currentKeyNo == TEST_APPLICATION_AUTH_KEY_NO,
            "Authentication succeeded but the authenticated key number is unexpected.");
    }

  private:
    std::shared_ptr<logicalaccess::Chip> chip_;
    std::shared_ptr<logicalaccess::DESFireCommands> desfireCommands_;
    std::shared_ptr<logicalaccess::DUOXCommands> duoxCommands_;
    std::shared_ptr<logicalaccess::DESFireChip> desfireChip_;
};
// ==============================================
// Safety / diagnostics
// ==============================================

void printTestSafetyPolicy(const DUOXTestContext &context)
{
    context.printSafetyPolicy({{"ChangeKey / ChangeKeyEV2", "NOT USED"},
                               {"ECC / CA operations", "NOT USED"},
                               {"Key-set operations", "NOT USED"},
                               {"SetConfiguration", "NOT USED"},
                               {"ManageKeyPair", "NOT USED"}});
}

// ==============================================
// Application creation
// ==============================================

void createTestApplication(DUOXTestContext &context, std::uint32_t aid, logicalaccess::DESFireKeyType keyType,
                           const char *description)
{
    context.authenticatePicc();
    context.requireApplicationAbsent(aid);

    log::traceOperation(std::string("Create ") + description + " test application " + formatAid(aid),
                        [&context, aid, keyType]()
                        { context.duox()->createApplication(aid, logicalaccess::KS_DEFAULT, 1, keyType); });

    require(context.applicationExists(aid), "Test application creation could not be verified : " + formatAid(aid));

    log::pass(std::string("Dedicated ") + description + " application created.");
}

// ==============================================
// Application configuration verification
// ==============================================

/** \brief Checks that the application key type reported by GetKeySettings matches the expected AES variant. */
void verifyApplicationConfiguration(DUOXTestContext &context, const std::uint32_t aid,
                                    const std::uint8_t expectedKeyType, const char *description)
{
    context.selectApplication(aid);

    const auto settings = context.duox()->getKeySettings();

    require(!settings.piccLevel, "GetKeySettings unexpectedly reports PICC-level context.");

    require(settings.numberOfKeys == 1,
        std::string("Newly created ") + description + " test application does not contain exactly one application key.");

    require(settings.keyType == expectedKeyType,
            std::string("Newly created ") + description +
                " test application has an unexpected key type. Expected " +
                hexValue(expectedKeyType) + ", received " +
                hexValue(settings.keyType) + ".");

    log::pass(std::string(description) + " application reports exactly one " + description + " key.");
    log::field("Number of keys", static_cast<unsigned int>(settings.numberOfKeys));
    log::field("Key type", hexValue(settings.keyType));
}

// ==============================================
// Authentication tests
// ==============================================

// Authentication uses application key 0, which was created by CreateApplication()

// Authentication succeeded if authenticateEV2First ()  returned without throwing.
// Verify the resulting LogicalAccess crypto state as well.

void testPiccAES128Authentication(DUOXTestContext &context)
{
    context.authenticatePicc();

    const auto crypto = context.crypto();

    require(crypto->d_currentAid == PICC_LEVEL_AID,
            "PICC authentication succeeded but current AID is not PICC level.");

    require(crypto->d_currentKeyNo == PICC_MASTER_KEY_NO,
            "PICC authentication succeeded but authenticated key number is unexpected.");

    require(crypto->d_auth_method == logicalaccess::CryptoMethod::CM_DUOX,
            "PICC authentication succeeded but authentication method is not DUOX.");

    log::pass("PICC AES-128 DUOX authentication succeeded.");
}

void testAES128ApplicationAuthentication(DUOXTestContext &context)
{
    const auto authenticationKey = createTestAES128ApplicationKey();

    require(authenticationKey->getKeyType() == logicalaccess::DF_KEY_AES, "Test authentication key is not AES-128.");

    require(authenticationKey->getLength() == 16, "Test authentication key is not 16 bytes / AES-128.");

    context.authenticateApplication(DUOX_TEST_AES128_APPLICATION_AID, authenticationKey, "AES-128");

    log::pass("AES-128 application authentication succeeded.");
    log::pass("Current AID remains " + formatAid(DUOX_TEST_AES128_APPLICATION_AID) + ".");
    log::pass("Authenticated key number is " + std::to_string(static_cast<unsigned int>(TEST_APPLICATION_AUTH_KEY_NO)) + ".");
    log::pass("Authentication method is DUOX.");
}

void testAES256ApplicationAuthentication(DUOXTestContext &context)
{
    const auto authenticationKey = createTestAES256ApplicationKey();

    require(authenticationKey->getKeyType() == logicalaccess::DF_KEY_AES256, "Test authentication key is not AES-256.");

    require(authenticationKey->getLength() == 32, "Test authentication key is not 32 bytes / AES-256.");

    context.authenticateApplication(DUOX_TEST_AES256_APPLICATION_AID, authenticationKey, "AES-256");

    log::pass("AES-256 application authentication succeeded.");
    log::pass("Current AID remains " + formatAid(DUOX_TEST_AES256_APPLICATION_AID) + ".");
    log::pass("Authenticated key number is " + std::to_string(static_cast<unsigned int>(TEST_APPLICATION_AUTH_KEY_NO)) + ".");
    log::pass("Authentication method is DUOX.");
}

// ==============================================
// Complete test
// ==============================================

/** \brief Runs the AES-128 / AES-256 application authentication suite (launch cleanup, tests, final cleanup). */
int runDUOXAESAuthenticationTest(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    DUOXTestContext context(chip);

    printTestSafetyPolicy(context);

    // The card is erased first because application deletion doesn't release all allocated NV memory on the target card
    // (delete-only fallback when a protected application is present)
    context.prepare();

    // Owns the deletion of both test applications once the first one is created (absent ones are skipped)
    duoxtest::TestApplicationCleanup cleanup(context, {DUOX_TEST_AES256_APPLICATION_AID, DUOX_TEST_AES128_APPLICATION_AID},
                                         false);

    TestSuite suite("DUOX AES AUTHENTICATION");

    // Tests depend on each other (an application must exist before being verified / authenticated)
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.afterAll = [&cleanup]() { cleanup.cleanup(); };
    suite.setHooks(hooks);

    // PICC AES-128 authentication
    suite.add("PICC AES-128 authentication", [&context]() { testPiccAES128Authentication(context); });

    // AES-128 application
    suite.add("Create AES-128 application",
              [&context, &cleanup]()
              {
                  cleanup.arm();
                  createTestApplication(context, DUOX_TEST_AES128_APPLICATION_AID, logicalaccess::DF_KEY_AES, "AES-128");
              });
    suite.add("Verify AES-128 application configuration",
              [&context]()
              { verifyApplicationConfiguration(context, DUOX_TEST_AES128_APPLICATION_AID, AES128_KEY_TYPE, "AES-128"); });
    suite.add("AES-128 application authentication", [&context]() { testAES128ApplicationAuthentication(context); });

    // AES-256 application
    suite.add("Create AES-256 application",
              [&context, &cleanup]()
              {
                  cleanup.arm();
                  createTestApplication(context, DUOX_TEST_AES256_APPLICATION_AID, logicalaccess::DF_KEY_AES256,
                                        "AES-256");
              });
    suite.add("Verify AES-256 application configuration",
              [&context]()
              { verifyApplicationConfiguration(context, DUOX_TEST_AES256_APPLICATION_AID, AES256_KEY_TYPE, "AES-256"); });
    suite.add("AES-256 application authentication", [&context]() { testAES256ApplicationAuthentication(context); });

    return suite.run();
}

} // namespace
// ==============================================
// Main
// ==============================================

int main()
{
    /*
     * SAFETY RULES
     *
     * 1 - CARD_PREPARATION_MODE defaults to EraseCard.
     * 2 - EraseCard is intentionally destructive and removes all applications and files from the dedicated test card.
     * 3 - The PICC Master Key is used only for authentication.
     * 4 - The PICC Master Key is never modified.
     * 5 - Two dedicated test applications are created :
     *         DUOX_TEST_AES128_APPLICATION_AID
     *         DUOX_TEST_AES256_APPLICATION_AID
     * 6 - Only those two test applications are deleted by RAII cleanup.
     * 7 - No ChangeKey operation is performed.
     * 8 - No ECC or CA operation is performed.
     * 9 - No key-set operation is performed.
     * 10 - No other application is modified.
     * 11 - The dedicated test applications are deleted by RAII.
     */

    log::banner("DUOX AES AUTHENTICATION TEST");

    try
    {
        log::field("AES-128 test app", formatAid(DUOX_TEST_AES128_APPLICATION_AID));
        log::field("AES-256 test app", formatAid(DUOX_TEST_AES256_APPLICATION_AID));
        log::field("PICC auth", "AES-128 / DUOX");
        log::field("AES-128 app auth", "AES-128 / DUOX");
        log::field("AES-256 app auth", "AES-256 / DUOX");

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

        // Execute the actual test. The cleanup owns the test applications after their creation.
        return runDUOXAESAuthenticationTest(session.chip());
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

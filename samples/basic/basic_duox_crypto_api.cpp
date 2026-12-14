/**
 * \file basic_duox_crypto_api.cpp
 * \brief Real card DUOX Crypto API integration tests
 *
 * Tests :
 *  - Generic CryptoRequest dispatch and payload validation
 *  - CryptoRequest_ECCSign :
 *      - Initialize
 *      - Update
 *      - Finalize
 *      - OneShot
 *      - OneShotPrecomputedHash
 *  - CryptoRequest_Echo :
 *      - Minimum payload
 *      - Standard payload
 *      - Maximum payload
 *      - Response integrity
 *  - ECC key number and input validation
 *
 * SAFETY :
 *  - The PICC is erased only when no protected (pre-provisioned) application is present
 *  - Only the dedicated test application is eligible for cleanup
 *  - The PICC Master Key and application authentication key are never changed
 *  - The ECC private key is generated on-card
 *  - No private key is imported or exported
 *
 * IMPORTANT :
 *  - Use a dedicated test card
 *  - Confirm the PICC AES Master Key matches the card
 *  - Confirm the selected application AID is reserved for this test
 *  - Configure CryptoRequest through SetConfiguration (0x15)
 *  - Ensure the configured communication mode matches CRYPTO_COMM_MODE
 *  - Ensure the ECC key policy permits CryptoRequest ECC signing
 */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <logicalaccess/bufferhelper.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>

#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>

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

// Dedicated test application
// Reserve this AID exclusively for this sample
constexpr std::uint32_t TEST_APPLICATION_AID = 0x123456;

// Application configuration
constexpr std::uint8_t APP_MASTER_KEY_NO = 0x00;

// ECC configuration
constexpr std::uint8_t ECC_KEY_NO = 0x00;

constexpr std::uint16_t ECC_KEY_POLICY = 0x0010; // Enables Crypto Request ECC Sign (Action 0x03)
constexpr std::uint32_t ECC_KEY_USAGE_COUNTER_LIMIT = 0x00000000;

// The write access condition must match the intended key policy
// 0x0E corresponds to free access with the configured Full communication mode
constexpr std::uint8_t ECC_KEY_WRITE_ACCESS = 0x0E;

// CryptoRequest communication mode
// Must match the card's SetConfiguration (0x15) configuration
constexpr EncryptionMode CRYPTO_COMM_MODE = CM_MAC;

// EraseCard : full PICC erase (refused when a protected application is present)
// Change to DeleteTestApplications to preserve unrelated card applications
constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

// Crypto API limits
constexpr std::size_t CRYPTO_MAX_COMMAND_DATA_SIZE = 0xFE;

constexpr std::size_t ECC_MAX_INPUT_SIZE = 0xEA;
constexpr std::size_t ECC_SHA256_SIZE = 32;
constexpr std::size_t ECC_SIGNATURE_SIZE = 64;

constexpr std::size_t ECHO_MIN_SIZE = 1;
constexpr std::size_t ECHO_MAX_SIZE = 254;

// ==============================================
// Test Credentials
// ==============================================

// Test keys must match the dedicated test card
// PICC Master Key : duoxtest::DEFAULT_PICC_MASTER_KEY_NO / DEFAULT_PICC_MASTER_KEY_HEX (common/duox_test_card.hpp)
constexpr char TEST_APPLICATION_AUTH_KEY_HEX[] = "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

// ==============================================
// Helpers
// ==============================================

void expectEmptyResponse(const ByteVector &response, const std::string &description)
{
    expectResponseSize(response, 0, description);
}

std::string commModeName(EncryptionMode mode)
{
    switch (mode)
    {
    case CM_PLAIN: return "CM_PLAIN";
    case CM_MAC: return "CM_MAC";
    case CM_ENCRYPT: return "CM_ENCRYPT";
    default: return "UNKNOWN";
    }
}

// ==============================================
// DUOX test context
// ==============================================

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{"Crypto API", TEST_APPLICATION_AID}};
    return configuration;
}

class DUOXTestContext : public duoxtest::DUOXTestCard
{
  public:
    explicit DUOXTestContext(const std::shared_ptr<Chip> &chip)
        : DUOXTestCard(chip, createCardConfiguration())
    {
    }

    void authenticateTestApplication()
    {
        authenticateApplication(TEST_APPLICATION_AID, APP_MASTER_KEY_NO, duoxtest::makeKey(TEST_APPLICATION_AUTH_KEY_HEX));
    }
};

void printTestSafetyPolicy(const DUOXTestContext &context)
{
    context.printSafetyPolicy({{"Application key", "NEVER CHANGED"},
                               {"ECC private key", "GENERATED ON-CARD"},
                               {"Key import / export", "NOT USED"}});
}

// ==============================================
// Application setup
// ==============================================

void createTestApplication(DUOXTestContext &context)
{
    context.authenticatePicc();

    context.requireApplicationAbsent(TEST_APPLICATION_AID);

    log::traceOperation("Create Crypto API test application " + formatAid(TEST_APPLICATION_AID), [&context]()
        {
            context.duox()->createApplication(TEST_APPLICATION_AID, KS_DEFAULT, 1, DF_KEY_AES);
        });

    require(context.applicationExists(TEST_APPLICATION_AID), "Test application creation could not be verified.");

    log::ok("Crypto API test application created.");
}

// ==============================================
// ECC key provisioning
// ==============================================

/** \brief Generates the on-card ECC key pair used by the CryptoRequest_ECCSign tests. */
ByteVector provisionECCKeyPair(DUOXTestContext &context)
{
    ByteVector publicKey;

    log::traceOperation(
        "Generate on-card NIST P-256 ECC key pair",
        [&context, &publicKey]()
        {
            publicKey = context.duox()->manageKeyPair(
                ECC_KEY_NO,
                DUOXManageKeyPairOption::GenerateKeyPair,
                CurveID::NIST_P256,
                ECC_KEY_POLICY,
                ECC_KEY_WRITE_ACCESS,
                ECC_KEY_USAGE_COUNTER_LIMIT,
                ByteVector(),
                CM_ENCRYPT);
        });

    // NIST P-256 uncompressed point : 0x04 || X(32) || Y(32)
    require(publicKey.size() == 65, "ECC key generation returned an invalid public key length. Expected 65 bytes.");

    require(publicKey.front() == 0x04, "ECC public key is not in uncompressed point format.");

    log::info("Generated ECC public key (" + std::to_string(publicKey.size()) + " bytes) : " + toHex(publicKey));

    log::pass("On-card ECC key pair provisioned.");

    return publicKey;
}

// ==============================================
// CryptoRequest - Helpers
// ==============================================

// This command is similar to getMaxEchoPayloadSize inside duoxiso7816commands.cpp. This can be improved.
constexpr std::size_t getMaxEchoPayloadSize(EncryptionMode commMode) noexcept
{
    constexpr std::size_t PLAIN_CRYPTO_ECHO_MAX_SIZE             = 0xFE;
    constexpr std::size_t MAC_CRYPTO_ECHO_MAX_SIZE               = 0xF6;
    constexpr std::size_t ISO7816_MAX_COMMAND_DATA_SIZE          = 0xFF;
    constexpr std::size_t SECURE_MESSAGING_MAC_SIZE              = 8;
    constexpr std::size_t SECURE_MESSAGING_ENCRYPTION_BLOCK_SIZE = 16;
    constexpr std::size_t CRYPTO_ACTION_SIZE                     = 1;

    switch (commMode)
    {
    case CM_PLAIN: return PLAIN_CRYPTO_ECHO_MAX_SIZE;

    case CM_MAC: return MAC_CRYPTO_ECHO_MAX_SIZE;

    case CM_ENCRYPT:
    {
        constexpr std::size_t maxEncryptedSize =
            ((ISO7816_MAX_COMMAND_DATA_SIZE - SECURE_MESSAGING_MAC_SIZE) /
             SECURE_MESSAGING_ENCRYPTION_BLOCK_SIZE) * SECURE_MESSAGING_ENCRYPTION_BLOCK_SIZE;

        constexpr std::size_t maxPlaintextSize = maxEncryptedSize - 1;

        return maxPlaintextSize - CRYPTO_ACTION_SIZE;
    }

    default: return 0;
    }
}

// ==============================================
// Generic CryptoRequest tests
// ==============================================

void testCryptoRequestValidation(DUOXTestContext &context)
{
    log::section("TEST : GENERIC CRYPTOREQUEST VALIDATION");

    // Unsupported action must be rejected locally
    log::traceOperation("Reject unsupported CryptoRequest action", [&context]()
        {
            expectException([&context]()
                {
                    context.duoxISO7816()->cryptoRequest(static_cast<CryptoAction>(0x7E), ByteVector(), CRYPTO_COMM_MODE);
                },
                "Unsupported CryptoRequest action");
        });

    // The action byte consumes one byte of the 255-byte command-data limit
    log::traceOperation("Reject oversized CryptoRequest command data", [&context]()
        {
            const ByteVector oversized(CRYPTO_MAX_COMMAND_DATA_SIZE + 1, 0xAA);

            expectException([&context, &oversized]()
                {
                    context.duoxISO7816()->cryptoRequest(CryptoAction::Echo, oversized, CRYPTO_COMM_MODE);
                },
                "Oversized CryptoRequest payload");
        });
}

// ==============================================
// CryptoRequest Echo tests
// ==============================================

ByteVector createEchoPayload(std::size_t size)
{
    ByteVector payload;
    payload.reserve(size);

    for (std::size_t i = 0; i < size; ++i)
    {
        payload.push_back(static_cast<std::uint8_t>((i * 37U + 0xA5U) & 0xFFU));
    }

    return payload;
}

void testEchoPayload(DUOXTestContext &context, const ByteVector &payload, const std::string &description)
{
    log::traceOperation(description, [&context, &payload]()
        {
            const ByteVector response = context.duoxISO7816()->cryptoRequestEcho(payload, CRYPTO_COMM_MODE);

            require(response == payload, "Echo response does not match the original input.");

            expectResponseSize(response, payload.size(), "Echo response");

            log::info("Echo payload : " + toHex(response));
        });
}

void testCryptoRequestEcho(DUOXTestContext &context)
{
    log::section("TEST : CRYPTOREQUEST ECHO");

    const std::size_t maxPayloadSize = getMaxEchoPayloadSize(CRYPTO_COMM_MODE);

    // Minimum supported input
    testEchoPayload(context, createEchoPayload(ECHO_MIN_SIZE),
                    "Echo minimum payload (" + std::to_string(ECHO_MIN_SIZE) + " byte)");

    // Typical payload
    testEchoPayload(context, createEchoPayload(16), "Echo standard payload (16 bytes)");

    // Maximum supported input for the selected communication mode
    testEchoPayload(context, createEchoPayload(maxPayloadSize),
                    "Echo maximum payload (" + std::to_string(maxPayloadSize) + " bytes)");

    // Invalid input lengths must be rejected locally
    log::traceOperation("Reject empty Echo payload", [&context]()
        {
            expectException([&context]()
                {
                    context.duoxISO7816()->cryptoRequestEcho(ByteVector(), CRYPTO_COMM_MODE);
                },
                "Empty Echo payload");
        });

    log::traceOperation("Reject oversized Echo payload", [&context, &maxPayloadSize]()
        {
            expectException([&context, &maxPayloadSize]()
                {
                    context.duoxISO7816()->cryptoRequestEcho(createEchoPayload(maxPayloadSize + 1), CRYPTO_COMM_MODE);
                },
                "Oversized Echo payload");
        });
}

// ==============================================
// ECC Sign validation tests
// ==============================================

void testECCSignInputValidation(DUOXTestContext &context)
{
    log::section("TEST : ECC SIGN INPUT VALIDATION");

    const ByteVector validInput = createEchoPayload(16);

    // Operations requiring a key number must reject an absent key
    log::traceOperation("Reject Initialize without key number", [&context, &validInput]()
        {
            expectException([&context, &validInput]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::Initialize,
                        validInput,
                        CRYPTO_COMM_MODE,
                        KeyNo());
                },
                "Initialize without key number");
        });

    log::traceOperation("Reject OneShot without key number", [&context, &validInput]()
        {
            expectException([&context, &validInput]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::OneShot,
                        validInput,
                        CRYPTO_COMM_MODE,
                        KeyNo());
                },
                "OneShot without key number");
        });

    // Update and Finalize must not accept a key number
    log::traceOperation("Reject Update with key number", [&context, &validInput]()
        {
            expectException([&context, &validInput]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::Update,
                        validInput,
                        CRYPTO_COMM_MODE,
                        KeyNo(ECC_KEY_NO));
                },
                "Update with key number");
        });

    log::traceOperation("Reject Finalize with key number", [&context]()
        {
            expectException([&context]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::Finalize,
                        ByteVector(),
                        CRYPTO_COMM_MODE,
                        KeyNo(ECC_KEY_NO));
                },
                "Finalize with key number");
        });

    // Application key numbers are restricted to 0...4
    log::traceOperation("Reject invalid application ECC key number", [&context, &validInput]()
        {
            expectException([&context, &validInput]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::Initialize,
                        validInput,
                        CRYPTO_COMM_MODE,
                        KeyNo(0x05));
                },
                "Application ECC key number 5");
        });

    // Raw input maximum is 234 bytes
    log::traceOperation("Reject oversized ECC raw input", [&context]()
        {
            expectException([&context]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::OneShot,
                        createEchoPayload(ECC_MAX_INPUT_SIZE + 1),
                        CRYPTO_COMM_MODE,
                        KeyNo(ECC_KEY_NO));
                },
                "ECC raw input exceeding 234 bytes");
        });

    // Precomputed SHA-256 hash must be exactly 32 bytes
    log::traceOperation("Reject undersized SHA-256 hash", [&context]()
        {
            expectException([&context]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::OneShotPrecomputedHash,
                        createEchoPayload(ECC_SHA256_SIZE - 1),
                        CRYPTO_COMM_MODE,
                        KeyNo(ECC_KEY_NO));
                },
                "31-byte SHA-256 hash");
        });

    log::traceOperation("Reject oversized SHA-256 hash", [&context]()
        {
            expectException([&context]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        ECCSignOperation::OneShotPrecomputedHash,
                        createEchoPayload(ECC_SHA256_SIZE + 1),
                        CRYPTO_COMM_MODE,
                        KeyNo(ECC_KEY_NO));
                },
                "33-byte SHA-256 hash");
        });

    log::traceOperation("Reject unsupported ECC Sign operation", [&context, &validInput]()
        {
            expectException([&context, &validInput]()
                {
                    context.duoxISO7816()->cryptoRequestECCSign(
                        static_cast<ECCSignOperation>(0xFF),
                        validInput,
                        CRYPTO_COMM_MODE,
                        KeyNo(ECC_KEY_NO));
                },
                "Unsupported ECC Sign operation");
        });
}

// ==============================================
// ECC Sign operation tests
// ==============================================

void testECCSignInitialize(DUOXTestContext &context, const ByteVector &inputData)
{
    log::section("TEST : ECC SIGN INITIALIZE");

    log::traceOperation("Initialize ECC signature operation", [&context, &inputData]()
        {
            const ByteVector response = context.duoxISO7816()->cryptoRequestECCSign(
                    ECCSignOperation::Initialize,
                    inputData,
                    CRYPTO_COMM_MODE,
                    KeyNo(ECC_KEY_NO));

            expectEmptyResponse(response, "Initialize response");
        });
}

void testECCSignUpdate(DUOXTestContext &context, const ByteVector &inputData)
{
    log::section("TEST : ECC SIGN UPDATE");

    log::traceOperation("Update ECC signature operation", [&context, &inputData]()
        {
            const ByteVector response = context.duoxISO7816()->cryptoRequestECCSign(
                    ECCSignOperation::Update,
                    inputData,
                    CRYPTO_COMM_MODE);

            expectEmptyResponse(response, "Update response");
        });
}

void testECCSignFinalize(DUOXTestContext &context, const ByteVector &inputData)
{
    log::section("TEST : ECC SIGN FINALIZE");

    log::traceOperation("Finalize ECC signature operation", [&context, &inputData]()
        {
            const ByteVector response = context.duoxISO7816()->cryptoRequestECCSign(
                    ECCSignOperation::Finalize,
                    inputData,
                    CRYPTO_COMM_MODE);
            
            expectResponseSize(response, ECC_SIGNATURE_SIZE, "Finalize signature response");

            log::info("Signature : " + toHex(response));
        });
}

void testECCSignIncremental(DUOXTestContext &context)
{
    log::section("TEST : ECC SIGN INCREMENTAL OPERATION");

    const ByteVector initializationData{
        0x10, 0x20, 0x30, 0x40,
        0x50, 0x60, 0x70, 0x80
    };

    const ByteVector updateData{
        0x90, 0xA0, 0xB0, 0xC0,
        0xD0, 0xE0, 0xF0, 0x11
    };

    // Exercise the complete Initialize -> Update -> Finalize sequence
    testECCSignInitialize(context, initializationData);
    testECCSignUpdate(context, updateData);
    testECCSignFinalize(context, ByteVector());
}

void testECCSignOneShot(DUOXTestContext &context)
{
    log::section("TEST : ECC SIGN ONESHOT");

    const ByteVector inputData = createEchoPayload(64);

    log::traceOperation("ECC OneShot with raw input", [&context, &inputData]()
        {
            const ByteVector response = context.duoxISO7816()->cryptoRequestECCSign(
                    ECCSignOperation::OneShot,
                    inputData,
                    CRYPTO_COMM_MODE,
                    KeyNo(ECC_KEY_NO));

            expectResponseSize(response, ECC_SIGNATURE_SIZE, "OneShot signature");

            log::info("Signature : " + toHex(response));
        });

    // Exercise the maximum supported raw input length
    log::traceOperation("ECC OneShot with maximum raw input (234 bytes)", [&context]()
        {
            const ByteVector maximumInput = createEchoPayload(ECC_MAX_INPUT_SIZE);

            const ByteVector response = context.duoxISO7816()->cryptoRequestECCSign(
                    ECCSignOperation::OneShot,
                    maximumInput,
                    CRYPTO_COMM_MODE,
                    KeyNo(ECC_KEY_NO));

            expectResponseSize(response, ECC_SIGNATURE_SIZE, "Maximum input OneShot signature");
        });
}

void testECCSignOneShotPrecomputedHash(DUOXTestContext &context)
{
    log::section("TEST : ECC SIGN ONESHOT PRECOMPUTED HASH");

    // Deterministic 32-byte test hash
    // This is an input test vector, not a production digest
    const ByteVector hash = {
        0xBA, 0x78, 0x16, 0xBF, 0x8F, 0x01, 0xCF, 0xEA,
        0x41, 0x41, 0x40, 0xDE, 0x5D, 0xAE, 0x22, 0x23,
        0xB0, 0x03, 0x61, 0xA3, 0x96, 0x17, 0x7A, 0x9C,
        0xB4, 0x10, 0xFF, 0x61, 0xF2, 0x00, 0x15, 0xAD
    };

    log::traceOperation("ECC OneShot with precomputed SHA-256 hash", [&context, &hash]()
        {
            const ByteVector response = context.duoxISO7816()->cryptoRequestECCSign(
                    ECCSignOperation::OneShotPrecomputedHash,
                    hash,
                    CRYPTO_COMM_MODE,
                    KeyNo(ECC_KEY_NO));

            expectResponseSize(response, ECC_SIGNATURE_SIZE, "Precomputed-hash signature");

            log::info("Signature : " + toHex(response));
        });
}

// ==============================================
// Complete Crypto API test suite
// ==============================================

/** \brief Runs the Crypto API suite in the dedicated test application (deleted at the end, even on failure). */
int runCryptoAPITests(DUOXTestContext &context)
{
    log::section("DUOX CRYPTO API CONFIGURATION");
    log::field("Test application", formatAid(TEST_APPLICATION_AID));
    log::field("ECC key number", std::to_string(ECC_KEY_NO));
    log::field("ECC curve", "NIST P-256");
    log::field("Crypto comm mode", commModeName(CRYPTO_COMM_MODE));

    // Launch cleanup
    context.prepare();

    // Owns the test application from its creation : deleted at the end, even on failure
    duoxtest::TestApplicationCleanup cleanup(context, {TEST_APPLICATION_AID}, false);

    TestSuite suite("DUOX CRYPTO API");

    // Every test depends on the application and ECC key provisioned by the first tests
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.afterAll = [&cleanup]() { cleanup.cleanup(); };
    suite.setHooks(hooks);

    suite.add("Create and authenticate test application",
              [&context, &cleanup]()
              {
                  log::section("TEST : APPLICATION SETUP");
                  cleanup.arm();
                  createTestApplication(context);
                  context.authenticateTestApplication();
                  log::pass("Test application authenticated.");
              });
    suite.add("Provision on-card ECC key pair",
              [&context]()
              {
                  log::section("TEST : ECC KEY PROVISIONING");
                  provisionECCKeyPair(context);
              });

    suite.add("Generic CryptoRequest validation", [&context]() { testCryptoRequestValidation(context); });
    suite.add("CryptoRequest Echo", [&context]() { testCryptoRequestEcho(context); });

    suite.add("ECC Sign input validation", [&context]() { testECCSignInputValidation(context); });
    suite.add("ECC Sign Initialize / Update / Finalize", [&context]() { testECCSignIncremental(context); });
    suite.add("ECC Sign OneShot", [&context]() { testECCSignOneShot(context); });
    suite.add("ECC Sign OneShotPrecomputedHash", [&context]() { testECCSignOneShotPrecomputedHash(context); });

    return suite.run();
}

} // namespace

// ==============================================
// Main
// ==============================================

int main()
{
    log::banner("DUOX CRYPTO API INTEGRATION TEST");

    try
    {
        CardSession session(cardReaderName());
        session.waitForCard();

        if (!duoxtest::isDUOXCard(session.chip()))
        {
            log::info("Card is not a DUOX card. Nothing will be modified.");
            return EXIT_SUCCESS;
        }

        log::info("DUOX card detected.");

        DUOXTestContext context(session.chip());

        printTestSafetyPolicy(context);

        return runCryptoAPITests(context);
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

/**
 * \file basic_desfire_sam.cpp
 * \brief Interactive DESFire EV1 integration test with SAM-based authentication.
 *
 * Sequence :
 *  1 - Prepare the card (erase it or delete the test application)
 *  2 - Create an AES application
 *  3 - Select the application
 *  4 - Authenticate through the SAM (AuthenticateHost or Lock/Unlock mode)
 *  5 - Create an encrypted data file
 *  6 - Write encrypted data
 *  7 - Change the application key
 *
 * Requires a configured SAM in the SAM reader and a DESFire EV1 card on the card reader
 * (see LLA_TEST_SAM_READER / LLA_TEST_CARD_READER). After each run, the test can be repeated.
 *
 * WARNING : by default the card is erased (PREPARATION_MODE), unless a protected application is present
 * (only the test application is then deleted). Use a dedicated test card.
 *
 * The card is left modified after each run : the test application remains with its changed key (step 7).
 * The next run's preparation erases or deletes it.
 */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>

#include <logicalaccess/plugins/cards/desfire/desfireev1commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>

#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816commands.hpp>

#include <common/test_card_safety.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_reader.hpp>

using namespace basic_test;

namespace
{

enum class SAMAuthenticationMode
{
    AuthenticateHost,
    LockUnlock
};

// DESFire command
struct DESFireContext
{
    std::shared_ptr<logicalaccess::DESFireCommands> commands;
    std::shared_ptr<logicalaccess::DESFireEV1Commands> ev1;
};

// Configuration
constexpr char SAM_TYPE[] = "SAM_AUTO";

constexpr std::size_t TOTAL_TEST_STEPS = 7;

constexpr std::uint32_t TEST_APPLICATION_ID = 1U;
constexpr std::uint8_t PICC_MASTER_KEY      = 0;
constexpr std::uint8_t SAM_AUTH_KEY         = 1;
constexpr std::uint8_t SAM_KEY_SLOT         = 2;

constexpr unsigned int DESFIRE_TIMEOUT_MS = 15000;

//constexpr SAMAuthenticationMode SAM_AUTHENTICATION_MODE = SAMAuthenticationMode::LockUnlock;
constexpr SAMAuthenticationMode SAM_AUTHENTICATION_MODE = SAMAuthenticationMode::AuthenticateHost;

constexpr const char *SAM_AUTHENTICATION_MODE_NAME =
    SAM_AUTHENTICATION_MODE == SAMAuthenticationMode::AuthenticateHost ? "AuthenticateHost" : "LockUnlock";

// Logging
void printBanner()
{
    log::banner("DESFire EV1 + SAM Integration Test");
    log::plain("");
    log::plain("This test validates the complete authentication flow between");
    log::plain("a DESFire EV1 card and a Secure Access Module (SAM)");
    log::plain("");
    log::plain("Hardware setup");
    log::plain("==============");
    log::plain("  SAM reader (LLA_TEST_SAM_READER)");
    log::plain("      " + samReaderName());
    log::plain("      -> Must contain a configured SAM");
    log::plain("");
    log::plain("  Card reader (LLA_TEST_CARD_READER)");
    log::plain("      " + cardReaderName());
    log::plain("      -> Must contain a DESFire EV1 card");
    log::plain("");
    log::plain("Hardware initialization");
    log::plain("=======================");
    log::plain("  - Initialize PC/SC reader");
    log::plain("  - Initialize and validate SAM");
    log::plain("  - Wait for DESFire EV1 card");
    log::plain("");
    log::plain("DESFire test sequence");
    log::plain("=====================");
    log::plain("  1 - Prepare card (erase content / remove test application)");
    log::plain("  2 - Create an AES application");
    log::plain("  3 - Select the application");
    log::plain("  4 - Authenticate through the SAM");
    log::plain("  5 - Create an encrypted data file");
    log::plain("  6 - Write encrypted data");
    log::plain("  7 - Change the application key");
    log::plain("");
    log::plain("Requirements");
    log::plain("============");
    log::plain("  - A configured SAM must already be inserted in the SAM reader");
    log::plain("  - A DESFire EV1 card must be presented on the card reader");
    log::plain("");
    log::plain("SAM configuration");
    log::plain("=================");
    log::plain("  Reader : " + samReaderName());
    log::plain("  Mode   : " + std::string(SAM_AUTHENTICATION_MODE_NAME));
    log::plain("");
    log::rule();
}

// DESFire
std::shared_ptr<logicalaccess::DESFireKey> createDefaultAESKey()
{
    auto key = std::make_shared<logicalaccess::DESFireKey>();
    key->setKeyType(logicalaccess::DF_KEY_AES);
    key->setData(logicalaccess::BufferHelper::fromHexString("00000000000000000000000000000000"));
    return key;
}

// DESFire
std::shared_ptr<logicalaccess::DESFireKey> createDefaultDESKey()
{
    auto key = std::make_shared<logicalaccess::DESFireKey>();
    key->setKeyType(logicalaccess::DF_KEY_DES);
    key->setData(logicalaccess::BufferHelper::fromHexString("00000000000000000000000000000000"));
    return key;
}

std::shared_ptr<logicalaccess::DESFireKey> createSAMAESKey()
{
    auto key = std::make_shared<logicalaccess::DESFireKey>();
    key->setKeyType(logicalaccess::DF_KEY_AES);
    auto storage = std::make_shared<logicalaccess::SAMKeyStorage>();
    storage->setKeySlot(SAM_KEY_SLOT);
    key->setKeyVersion(0);
    key->setKeyStorage(storage);
    return key;
}

std::shared_ptr<logicalaccess::DESFireKey> createSAMUnlockKey()
{
    auto key = std::make_shared<logicalaccess::DESFireKey>();
    key->setKeyType(logicalaccess::DF_KEY_AES);
    key->setData(logicalaccess::BufferHelper::fromHexString("00000000000000000000000000000000"));
    return key;
}

void resetCard(const std::shared_ptr<logicalaccess::DESFireCommands> &commands)
{
    commands->selectApplication(0);
    commands->authenticate(PICC_MASTER_KEY, createDefaultDESKey());
    commands->erase();
}

enum class CardPreparationMode
{
    EraseCard,
    DeleteTestApplication
};

constexpr CardPreparationMode PREPARATION_MODE = CardPreparationMode::EraseCard;

// SAM configuration
void configureSAM(const std::shared_ptr<logicalaccess::ReaderConfiguration> &configuration)
{
    auto isoReader = std::dynamic_pointer_cast<logicalaccess::ISO7816ReaderUnit>(configuration->getReaderUnit());

    if (!isoReader)
        throw std::runtime_error("The selected reader does not implement ISO7816ReaderUnit.");

    auto isoConfiguration =
        std::dynamic_pointer_cast<logicalaccess::ISO7816ReaderUnitConfiguration>(isoReader->getConfiguration());

    if (!isoConfiguration)
        throw std::runtime_error("Unable to retrieve the ISO7816 reader configuration.");

    const std::string samReader = samReaderName();

    isoConfiguration->setSAMReaderName(samReader);
    isoConfiguration->setSAMType(SAM_TYPE);
    isoConfiguration->setSAMUnlockKey(createSAMUnlockKey(), SAM_AUTH_KEY);

    // The SAM performs the authentication while remaining unlocked.
    isoConfiguration->setUseSAMAuthenticateHost(SAM_AUTHENTICATION_MODE == SAMAuthenticationMode::AuthenticateHost);

    // Automatically connect to the SAM reader.
    isoConfiguration->setAutoConnectToSAMReader(true);

    log::info("SAM reader : " + samReader);
    log::info("SAM mode : " + std::string(SAM_AUTHENTICATION_MODE_NAME));
    log::ok("SAM configuration completed.");
}

DESFireContext createDESFireContext(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    DESFireContext context;
    context.commands = std::dynamic_pointer_cast<logicalaccess::DESFireCommands>(chip->getCommands());
    context.ev1 = std::dynamic_pointer_cast<logicalaccess::DESFireEV1Commands>(chip->getCommands());

    if (!context.commands)
        throw std::runtime_error("The detected card does not expose DESFireCommands.");
    if (!context.ev1)
        throw std::runtime_error("The detected card does not expose DESFireEV1Commands. Please present a DESFire EV1 card.");

    return context;
}

// Card preparation
void deleteExistingApplication(const DESFireContext &context)
{
    log::info("Removing previous test application if present...");
    context.commands->selectApplication(0);
    const auto applications = context.commands->getApplicationIDs();

    if (std::find(applications.begin(), applications.end(), TEST_APPLICATION_ID) == applications.end())
    {
        log::info("No previous test application found.");
        return;
    }

    log::info("A previous test application was found.");
    context.commands->authenticate(PICC_MASTER_KEY, createDefaultDESKey());
    context.commands->deleteApplication(TEST_APPLICATION_ID);
    log::ok("Existing test application removed.");
}

/**
 * \brief Returns true (with a warning per application) when a protected application is present on the card.
 *
 * The full erase is then refused : only the test application is deleted.
 */
bool hasProtectedApplication(const DESFireContext &context)
{
    context.commands->selectApplication(0);
    const auto applications = context.commands->getApplicationIDs();

    bool found = false;

    for (const auto &application : protectedApplications())
    {
        if (std::find(applications.begin(), applications.end(), application.aid) != applications.end())
        {
            log::warn("Protected application present : " + application.name + " (" + formatAid(application.aid) +
                      "). Full erase refused, only the test application will be deleted.");
            found = true;
        }
    }

    return found;
}

/**
 * \brief Erases the card or deletes the test application, according to PREPARATION_MODE.
 *
 * The full erase is refused when a protected application is present (see test_card_safety.hpp).
 */
void prepareCard(const DESFireContext &context)
{
    log::step(1, TOTAL_TEST_STEPS, "Preparing card");
    if (PREPARATION_MODE == CardPreparationMode::EraseCard && !hasProtectedApplication(context))
    {
        log::info("Card preparation mode : full erase.");
        resetCard(context.commands);
    }
    else
    {
        log::info("Card preparation mode : removing test application only.");
        deleteExistingApplication(context);
    }
    log::ok("Card preparation completed.");
}

// DESFire integration test steps
void createApplication(const DESFireContext &context)
{
    log::step(2, TOTAL_TEST_STEPS, "Creating AES application");
    context.ev1->createApplication(TEST_APPLICATION_ID, logicalaccess::KS_DEFAULT, 2, logicalaccess::DF_KEY_AES);
    log::pass("AES application created.");
    log::step(3, TOTAL_TEST_STEPS, "Selecting application");
    context.commands->selectApplication(TEST_APPLICATION_ID);
    log::pass("Application selected.");
}

std::shared_ptr<logicalaccess::DESFireKey> authenticate(const DESFireContext &context)
{
    log::step(4, TOTAL_TEST_STEPS, "Authenticating through the SAM");
    //auto key = createDefaultAESKey();
    auto key = createSAMAESKey();
    context.commands->authenticate(PICC_MASTER_KEY, key);
    log::pass("Authentication successful.");
    return key;
}

void createEncryptedFile(const DESFireContext &context)
{
    log::step(5, TOTAL_TEST_STEPS, "Creating encrypted standard data file");
    logicalaccess::DESFireAccessRights rights;
    rights.readAccess         = logicalaccess::AR_KEY0;
    rights.writeAccess        = logicalaccess::AR_KEY0;
    rights.readAndWriteAccess = logicalaccess::AR_KEY0;
    rights.changeAccess       = logicalaccess::AR_KEY0;
    context.commands->createStdDataFile(0, logicalaccess::CM_ENCRYPT, rights, 8);
    log::pass("Encrypted file created.");
}

void writeEncryptedData(const DESFireContext &context)
{
    log::step(6, TOTAL_TEST_STEPS, "Writing encrypted data");
    const ByteVector payload = {0x01, 0x02, 0x03};
    context.commands->writeData(0, 0, payload, logicalaccess::CM_ENCRYPT);
    log::pass("Encrypted write completed.");
}

void changeApplicationKey(const DESFireContext &context, const std::shared_ptr<logicalaccess::DESFireKey> &key)
{
    log::step(7, TOTAL_TEST_STEPS, "Changing application key");
    context.commands->changeKey(PICC_MASTER_KEY, key);
    log::pass("Application key updated.");
}

// Complete integration test
void executeIntegrationTest(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    auto context = createDESFireContext(chip);
    prepareCard(context);
    createApplication(context);

    const auto key = authenticate(context);
    createEncryptedFile(context);
    writeEncryptedData(context);
    changeApplicationKey(context, key);

    log::blank();
    log::rule();
    log::pass("DESFire EV1 + SAM integration test completed successfully.");
    log::rule();
}

/** \brief Asks whether the integration test must be run again. */
bool askRetry(const std::string &message)
{
    log::blank();
    log::prompt(message + " (Y/N) : ");
    char answer{};
    std::cin >> answer;
    return answer == 'y' || answer == 'Y';
}
} // namespace

int main()
{
    bool firstRun = true;

    printBanner();

    while (true)
    {
        try
        {
            if (!firstRun)
                log::rule();

            // Both readers are selected by name (see LLA_TEST_CARD_READER / LLA_TEST_SAM_READER)
            CardSession session(cardReaderName(), "DESFireEV1");
            configureSAM(session.configuration());

            session.waitForCard(DESFIRE_TIMEOUT_MS);
            executeIntegrationTest(session.chip());

            if (!askRetry("Run another test ?"))
                return EXIT_SUCCESS;
        }
        catch (const std::exception &exception) // NOSONAR - interactive loop : any error must lead to the retry prompt
        {
            log::rule();
            log::fail("Integration test failed", exception.what());
            log::rule();
            if (!askRetry("Retry ?"))
                return EXIT_FAILURE;
        }
        catch (...) // NOSONAR - interactive loop : any error must lead to the retry prompt
        {
            log::rule();
            log::fail("Integration test failed", "unknown error");
            log::rule();
            if (!askRetry("Retry ?"))
                return EXIT_FAILURE;
        }
        firstRun = false;
    }
    return EXIT_SUCCESS; // Unreachable but avoids compiler warning
}
/**
 * \file desfire_test_card.cpp
 * \brief Implementation of the shared DESFire EV2 / EV3 card management (see desfire_test_card.hpp).
 */

#include <common/desfire_test_card.hpp>

#include <common/test_assert.hpp>
#include <common/test_format.hpp>
#include <common/test_log.hpp>

#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>

#include <algorithm>
#include <exception>

namespace basic_test
{
namespace desfiretest
{

namespace
{

bool contains(const std::vector<unsigned int> &applications, std::uint32_t aid)
{
    return std::find(applications.begin(), applications.end(), aid) != applications.end();
}

} // namespace

std::shared_ptr<logicalaccess::DESFireKey> makeKey(const std::string &hex, logicalaccess::DESFireKeyType type,
                                                   std::uint8_t version)
{
    auto key = std::make_shared<logicalaccess::DESFireKey>();
    key->setKeyType(type);
    key->fromString(hex);
    key->setKeyVersion(version);
    return key;
}

bool isDESFireEV2OrEV3(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    return chip && (chip->getCardType() == CHIP_DESFIRE_EV2 || chip->getCardType() == CHIP_DESFIRE_EV3);
}

DESFireGeneration generationOf(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    require(isDESFireEV2OrEV3(chip), "Card is not a DESFire EV2 / EV3.");
    return chip->getCardType() == CHIP_DESFIRE_EV3 ? DESFireGeneration::EV3 : DESFireGeneration::EV2;
}

const char *generationName(DESFireGeneration generation)
{
    return generation == DESFireGeneration::EV3 ? "DESFire EV3" : "DESFire EV2";
}

// ----------------------------------------
// DESFireTestCard
// ----------------------------------------

DESFireTestCard::DESFireTestCard(const std::shared_ptr<logicalaccess::Chip> &chip,
                                 DESFireCardConfiguration configuration)
    : configuration_(std::move(configuration))
    , chip_(chip)
    , generation_(generationOf(chip))
{
    commands_ = std::dynamic_pointer_cast<logicalaccess::DESFireEV2ISO7816Commands>(chip_->getCommands());
    requireNonNull(commands_, "DESFire EV2 / EV3 card does not expose DESFireEV2ISO7816Commands.");

    for (const auto &application : configuration_.testApplications)
    {
        require(application.aid != PICC_LEVEL_AID,
                "Safety check failed : test application " + application.name + " cannot target the PICC level.");
        require(!isProtectedApplication(application.aid),
                "Safety check failed : test application " + application.name + " uses a protected AID.");
    }
}

const DESFireCardConfiguration &DESFireTestCard::configuration() const
{
    return configuration_;
}

DESFireGeneration DESFireTestCard::generation() const
{
    return generation_;
}

const std::shared_ptr<logicalaccess::DESFireEV2ISO7816Commands> &DESFireTestCard::commands() const
{
    return commands_;
}

void DESFireTestCard::selectPicc()
{
    log::traceOperation("Select PICC level", [this]() { commands_->selectApplication(PICC_LEVEL_AID); });
}

void DESFireTestCard::selectApplication(std::uint32_t aid)
{
    require(aid != PICC_LEVEL_AID, "Safety check failed : application AID cannot equal the PICC level.");

    log::traceOperation("Select application " + formatAid(aid), [this, aid]() { commands_->selectApplication(aid); });
}

void DESFireTestCard::authenticatePicc()
{
    selectPicc();

    log::traceOperation("Authenticate PICC Master Key",
                        [this]()
                        {
                            commands_->authenticate(configuration_.piccMasterKeyNo,
                                                    makeKey(configuration_.piccMasterKeyHex,
                                                            configuration_.piccMasterKeyType));
                        });
}

void DESFireTestCard::authenticateApplication(std::uint32_t aid, std::uint8_t keyNo,
                                              const std::shared_ptr<logicalaccess::DESFireKey> &key)
{
    selectApplication(aid);

    log::traceOperation("Authenticate application " + formatAid(aid) + " key " + std::to_string(keyNo),
                        [this, keyNo, &key]() { commands_->authenticate(keyNo, key); });
}

std::vector<unsigned int> DESFireTestCard::applications() const
{
    return commands_->getApplicationIDs();
}

bool DESFireTestCard::applicationExists(std::uint32_t aid) const
{
    return contains(applications(), aid);
}

std::vector<unsigned int> DESFireTestCard::listApplications() const
{
    const auto aids = applications();

    log::info("Applications on card : " + (aids.empty() ? std::string("none") : std::to_string(aids.size())));
    for (const auto aid : aids)
        log::info("  - AID " + formatAid(aid) + applicationName(aid));

    return aids;
}

std::vector<Application> DESFireTestCard::protectedApplicationsOnCard() const
{
    const auto aids = applications();
    std::vector<Application> present;

    for (const auto &application : protectedApplications())
    {
        if (contains(aids, application.aid))
            present.push_back(application);
    }

    return present;
}

void DESFireTestCard::requireApplicationAbsent(std::uint32_t aid) const
{
    require(!applicationExists(aid), "Test application" + applicationName(aid) + " already exists : " + formatAid(aid));
}

void DESFireTestCard::requireTestApplicationsAbsent() const
{
    for (const auto &application : configuration_.testApplications)
        requireApplicationAbsent(application.aid);
}

void DESFireTestCard::createApplication(std::uint32_t aid, logicalaccess::DESFireKeyType keyType)
{
    require(isTestApplication(aid), "SAFETY FAILURE : refusing to create a non test application " + formatAid(aid) + ".");

    authenticatePicc();

    // Only the application currently being created must be absent
    requireApplicationAbsent(aid);

    // DESFireEV2Commands overload : the EV1 one has the same leading parameters
    auto &ev2 = static_cast<logicalaccess::DESFireEV2Commands &>(*commands_);
    log::traceOperation("Create test application " + formatAid(aid) + applicationName(aid),
                        [&ev2, aid, keyType]() { ev2.createApplication(aid, logicalaccess::KS_DEFAULT, 1, keyType); });

    require(applicationExists(aid), "Application creation could not be verified : " + formatAid(aid));

    log::ok("Test application " + formatAid(aid) + applicationName(aid) + " created.");
}

void DESFireTestCard::deleteApplication(std::uint32_t aid)
{
    require(aid != PICC_LEVEL_AID, "SAFETY FAILURE : refusing to delete the PICC level.");
    require(!isProtectedApplication(aid),
            "SAFETY FAILURE : refusing to delete protected application" + applicationName(aid) + " " + formatAid(aid) + ".");
    require(isTestApplication(aid), "SAFETY FAILURE : refusing to delete a non test application " + formatAid(aid) + ".");

    authenticatePicc();

    if (!applicationExists(aid))
    {
        log::info("Application " + formatAid(aid) + applicationName(aid) + " does not exist. Nothing to delete.");
        return;
    }

    log::traceOperation("Delete test application " + formatAid(aid) + applicationName(aid),
                        [this, aid]() { commands_->deleteApplication(aid); });

    require(!applicationExists(aid), "Test application " + formatAid(aid) + " still exists after deletion.");

    log::ok("Test application " + formatAid(aid) + applicationName(aid) + " deleted.");
}

void DESFireTestCard::deleteTestApplications()
{
    for (const auto &application : configuration_.testApplications)
        deleteApplication(application.aid);
}

void DESFireTestCard::eraseCard()
{
    // Last line of defence : erase() would destroy pre-provisioned applications
    const auto present = protectedApplicationsOnCard();
    require(present.empty(), "SAFETY FAILURE : refusing to erase a card containing the protected application " +
                                 (present.empty() ? std::string() : present.front().name + " " + formatAid(present.front().aid)) +
                                 ".");

    log::warn("This operation will permanently remove ALL applications and files from the card.");
    log::warn("The PICC Master Key will NOT be modified.");

    authenticatePicc();

    log::traceOperation("Erase / format PICC", [this]() { commands_->erase(); });

    require(applications().empty(), "PICC erase completed but applications are still reported.");

    log::ok("PICC erased : application list is empty.");
}

void DESFireTestCard::prepare()
{
    log::section(std::string(generationName(generation_)) + " CARD PREPARATION");

    listApplications();

    const bool erase   = configuration_.preparationMode == CardPreparationMode::EraseCard;
    const auto present = protectedApplicationsOnCard();

    if (erase && present.empty())
    {
        log::info("Preparation mode : FULL PICC ERASE");
        eraseCard();
    }
    else
    {
        for (const auto &application : present)
            log::warn("Protected application present : " + application.name + " " + formatAid(application.aid) +
                      (erase ? ". Full PICC erase is FORBIDDEN." : "."));

        log::info("Preparation mode : DELETE TEST APPLICATIONS ONLY");
        deleteTestApplications();
    }

    requireTestApplicationsAbsent();
    log::ok("Test application AIDs are available.");
}

void DESFireTestCard::printSafetyPolicy(const std::vector<std::pair<std::string, std::string>> &suiteEntries) const
{
    const bool erase = configuration_.preparationMode == CardPreparationMode::EraseCard;

    std::string testAids;
    for (const auto &application : configuration_.testApplications)
        testAids += (testAids.empty() ? "" : ", ") + formatAid(application.aid);

    std::string protectedAids;
    for (const auto &application : protectedApplications())
        protectedAids += (protectedAids.empty() ? "" : ", ") + formatAid(application.aid) + " (" + application.name + ")";

    log::section(std::string(generationName(generation_)) + " TEST SAFETY POLICY");
    log::taggedField("SAFETY", "Preparation mode", erase ? "FULL PICC ERASE" : "DELETE TEST APPLICATIONS");
    log::taggedField("SAFETY", "Test AIDs", testAids);
    log::taggedField("SAFETY", "Protected AIDs", protectedAids + " : NEVER MODIFIED");
    log::taggedField("SAFETY", "PICC Master Key", "AUTHENTICATION ONLY");
    log::taggedField("SAFETY", "Card content",
                     erase ? "WILL BE ERASED (unless a protected application is present)" : "TEST APPLICATIONS ONLY");

    for (const auto &entry : suiteEntries)
        log::taggedField("SAFETY", entry.first, entry.second);
}

bool DESFireTestCard::isTestApplication(std::uint32_t aid) const
{
    return std::any_of(configuration_.testApplications.begin(), configuration_.testApplications.end(),
                       [aid](const Application &application) { return application.aid == aid; });
}

std::string DESFireTestCard::applicationName(std::uint32_t aid) const
{
    for (const auto &application : configuration_.testApplications)
    {
        if (application.aid == aid)
            return " (" + application.name + ")";
    }

    for (const auto &application : protectedApplications())
    {
        if (application.aid == aid)
            return " (" + application.name + ", PROTECTED)";
    }

    return {};
}

// ----------------------------------------
// TestApplicationCleanup
// ----------------------------------------

TestApplicationCleanup::TestApplicationCleanup(DESFireTestCard &card, std::vector<std::uint32_t> aids, bool armed)
    : card_(card)
    , aids_(std::move(aids))
    , armed_(armed)
{
    for (const auto aid : aids_)
    {
        require(aid != PICC_LEVEL_AID, "Test application cleanup cannot target the PICC level.");
        require(!isProtectedApplication(aid), "Test application cleanup cannot target a protected application.");
    }
}

TestApplicationCleanup::~TestApplicationCleanup()
{
    if (!armed_)
        return;

    try
    {
        cleanup();
    }
    catch (const std::exception &exception) // NOSONAR - destructor must never let an exception escape
    {
        log::warn(std::string("Automatic test application cleanup failed : ") + exception.what());
        log::warn("Manual cleanup may be required (PICC Master Key authentication).");
    }
    catch (...) // NOSONAR - destructor must never let an exception escape
    {
        log::warn("Automatic test application cleanup failed with an unknown error.");
        log::warn("Manual cleanup may be required (PICC Master Key authentication).");
    }
}

void TestApplicationCleanup::arm()
{
    armed_ = true;
}

bool TestApplicationCleanup::armed() const
{
    return armed_;
}

void TestApplicationCleanup::cleanup()
{
    if (!armed_)
        return;

    log::tagged("CLEANUP", "Deleting test application(s) created by this execution...");

    std::exception_ptr firstFailure;

    // Attempt every deletion even if a previous one fails
    for (const auto aid : aids_)
    {
        try
        {
            card_.deleteApplication(aid);
        }
        catch (...) // NOSONAR - attempt every deletion, the first failure is rethrown afterwards
        {
            if (!firstFailure)
                firstFailure = std::current_exception();
        }
    }

    if (firstFailure)
        std::rethrow_exception(firstFailure);

    armed_ = false;

    log::tagged("CLEANUP", "Test application cleanup completed.");
}

} // namespace desfiretest
} // namespace basic_test

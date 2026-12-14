/**
 * \file duox_test_card.cpp
 * \brief Implementation of the shared DUOX card management (see duox_test_card.hpp).
 */

#include <common/duox_test_card.hpp>

#include <common/test_assert.hpp>

#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>

#include <algorithm>
#include <exception>
#include <stdexcept>

#include <logicalaccess/bufferhelper.hpp>

namespace basic_test
{
namespace duoxtest
{

namespace
{

bool contains(const std::vector<unsigned int> &applications, std::uint32_t aid)
{
    return std::find(applications.begin(), applications.end(), aid) != applications.end();
}

} // namespace

// ----------------------------------------
// Keys
// ----------------------------------------

std::shared_ptr<logicalaccess::DESFireKey> makeKey(const std::string &hex, logicalaccess::DESFireKeyType type,
                                                   std::uint8_t version)
{
    auto key = std::make_shared<logicalaccess::DESFireKey>();
    key->setKeyType(type);
    key->fromString(hex);
    key->setKeyVersion(version);
    return key;
}

// ----------------------------------------
// Card detection
// ----------------------------------------

bool isDUOXCard(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    return chip && chip->getCardType() == "DUOX";
}

// ----------------------------------------
// DUOXTestCard
// ----------------------------------------

DUOXTestCard::DUOXTestCard(const std::shared_ptr<logicalaccess::Chip> &chip, DUOXCardConfiguration configuration)
    : configuration_(std::move(configuration))
    , chip_(chip)
{
    requireNonNull(chip_, "DUOX chip is null.");

    const auto commands = chip_->getCommands();
    requireNonNull(commands, "Card command interface is unavailable.");

    desfire_ = std::dynamic_pointer_cast<logicalaccess::DESFireCommands>(commands);
    requireNonNull(desfire_, "DUOX card does not expose DESFireCommands.");

    duox_ = std::dynamic_pointer_cast<logicalaccess::DUOXCommands>(commands);
    requireNonNull(duox_, "DUOX card does not expose DUOXCommands.");

    duoxISO7816_ = std::dynamic_pointer_cast<logicalaccess::DUOXISO7816Commands>(commands);
    requireNonNull(duoxISO7816_, "DUOX card does not expose DUOXISO7816Commands.");

    desfireChip_ = std::dynamic_pointer_cast<logicalaccess::DESFireChip>(chip_);
    requireNonNull(desfireChip_, "DUOX card is not accessible as DESFireChip.");

    for (const auto &application : configuration_.testApplications)
    {
        require(application.aid != PICC_LEVEL_AID,
                "Safety check failed : test application " + application.name + " cannot target the PICC level.");
        require(!isProtectedApplication(application.aid),
                "Safety check failed : test application " + application.name + " uses a protected AID.");
    }
}

const DUOXCardConfiguration &DUOXTestCard::configuration() const
{
    return configuration_;
}

const std::shared_ptr<logicalaccess::Chip> &DUOXTestCard::chip() const
{
    return chip_;
}

const std::shared_ptr<logicalaccess::DESFireCommands> &DUOXTestCard::desfire() const
{
    return desfire_;
}

const std::shared_ptr<logicalaccess::DUOXCommands> &DUOXTestCard::duox() const
{
    return duox_;
}

const std::shared_ptr<logicalaccess::DUOXISO7816Commands> &DUOXTestCard::duoxISO7816() const
{
    return duoxISO7816_;
}

const std::shared_ptr<logicalaccess::DESFireChip> &DUOXTestCard::desfireChip() const
{
    return desfireChip_;
}

std::shared_ptr<logicalaccess::DESFireCrypto> DUOXTestCard::crypto() const
{
    auto crypto = desfireChip_->getCrypto();
    requireNonNull(crypto, "DESFire crypto context is not initialized.");
    return crypto;
}

void DUOXTestCard::selectPicc()
{
    log::traceOperation("Select PICC level", [this]() { duox_->selectApplication(PICC_LEVEL_AID); });
}

void DUOXTestCard::selectApplication(std::uint32_t aid)
{
    require(aid != PICC_LEVEL_AID, "Safety check failed : application AID cannot equal the PICC level.");

    log::traceOperation("Select application " + formatAid(aid), [this, aid]() { duox_->selectApplication(aid); });
}

void DUOXTestCard::authenticatePicc()
{
    selectPicc();

    log::traceOperation("Authenticate PICC Master Key",
                        [this]()
                        {
                            duox_->authenticateEV2First(configuration_.piccMasterKeyNo,
                                                        makeKey(configuration_.piccMasterKeyHex));
                        });
}

void DUOXTestCard::authenticateApplication(std::uint32_t aid, std::uint8_t keyNo,
                                           const std::shared_ptr<logicalaccess::DESFireKey> &key)
{
    selectApplication(aid);

    log::traceOperation("Authenticate application " + formatAid(aid) + " key " + std::to_string(keyNo),
                        [this, keyNo, &key]() { duox_->authenticateEV2First(keyNo, key); });
}

std::vector<unsigned int> DUOXTestCard::applications() const
{
    return desfire_->getApplicationIDs();
}

bool DUOXTestCard::applicationExists(std::uint32_t aid) const
{
    return contains(applications(), aid);
}

std::vector<unsigned int> DUOXTestCard::listApplications() const
{
    const auto aids = applications();

    if (aids.empty())
    {
        log::info("Applications on card : none");
        return aids;
    }

    log::info("Applications on card : " + std::to_string(aids.size()));

    for (const auto aid : aids)
        log::info("  - AID " + formatAid(aid) + applicationName(aid));

    return aids;
}

std::vector<Application> DUOXTestCard::protectedApplicationsOnCard() const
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

void DUOXTestCard::requireApplicationAbsent(std::uint32_t aid) const
{
    require(!applicationExists(aid), "Test application" + applicationName(aid) + " already exists : " + formatAid(aid));
}

void DUOXTestCard::requireTestApplicationsAbsent() const
{
    for (const auto &application : configuration_.testApplications)
        requireApplicationAbsent(application.aid);
}

void DUOXTestCard::deleteApplication(std::uint32_t aid)
{
    require(aid != PICC_LEVEL_AID, "SAFETY FAILURE : refusing to delete the PICC level.");
    require(!isProtectedApplication(aid),
            "SAFETY FAILURE : refusing to delete protected application" + applicationName(aid) + " " + formatAid(aid) + ".");

    authenticatePicc();

    if (!applicationExists(aid))
    {
        log::info("Application " + formatAid(aid) + applicationName(aid) + " does not exist. Nothing to delete.");
        return;
    }

    log::traceOperation("Delete test application " + formatAid(aid) + applicationName(aid),
                        [this, aid]() { desfire_->deleteApplication(aid); });

    require(!applicationExists(aid), "Test application " + formatAid(aid) + " still exists after deletion.");

    log::ok("Test application " + formatAid(aid) + applicationName(aid) + " deleted.");
}

void DUOXTestCard::deleteTestApplications()
{
    for (const auto &application : configuration_.testApplications)
        deleteApplication(application.aid);
}

void DUOXTestCard::eraseCard()
{
    // Last line of defence : erase() would destroy pre-provisioned applications
    const auto present = protectedApplicationsOnCard();
    require(present.empty(), "SAFETY FAILURE : refusing to erase a card containing the protected application " +
                                 (present.empty() ? std::string() : present.front().name + " " + formatAid(present.front().aid)) +
                                 ".");

    log::warn("This operation will permanently remove ALL applications and files from the card.");
    log::warn("The PICC Master Key will NOT be modified.");

    authenticatePicc();

    // IMPORTANT :
    // Erase is a PICC-level destructive operation !
    // Do not rely on the previous authentication/session remaining valid after the erase
    log::traceOperation("Erase / format PICC", [this]() { desfire_->erase(); });

    require(applications().empty(), "PICC erase completed but applications are still reported.");

    log::ok("PICC erased : application list is empty.");
    log::info("NV memory is now available for reuse.");
}

void DUOXTestCard::prepare()
{
    log::section("DUOX CARD PREPARATION");

    listApplications();

    if (configuration_.preparationMode == CardPreparationMode::EraseCard)
    {
        const auto present = protectedApplicationsOnCard();

        if (present.empty())
        {
            log::info("Preparation mode : FULL PICC ERASE");
            eraseCard();
        }
        else
        {
            for (const auto &application : present)
                log::warn("Protected application present : " + application.name + " " + formatAid(application.aid) +
                          ". Full PICC erase is FORBIDDEN.");

            log::warn("Falling back to : DELETE TEST APPLICATIONS ONLY.");
            log::warn("NV memory of deleted applications is NOT released by this mode.");
            deleteTestApplications();
        }
    }
    else
    {
        log::info("Preparation mode : DELETE TEST APPLICATIONS ONLY");
        deleteTestApplications();
    }

    requireTestApplicationsAbsent();
    log::ok("Test application AIDs are available.");
}

void DUOXTestCard::printSafetyPolicy(const std::vector<std::pair<std::string, std::string>> &suiteEntries) const
{
    const bool erase = configuration_.preparationMode == CardPreparationMode::EraseCard;

    std::string testAids;
    for (const auto &application : configuration_.testApplications)
        testAids += (testAids.empty() ? "" : ", ") + formatAid(application.aid);

    std::string protectedAids;
    for (const auto &application : protectedApplications())
        protectedAids += (protectedAids.empty() ? "" : ", ") + formatAid(application.aid) + " (" + application.name + ")";

    log::section("DUOX TEST SAFETY POLICY");
    log::taggedField("SAFETY", "Preparation mode", erase ? "FULL PICC ERASE" : "DELETE TEST APPLICATIONS");
    log::taggedField("SAFETY", "Test AIDs", testAids);
    log::taggedField("SAFETY", "Protected AIDs", protectedAids + " : NEVER MODIFIED");
    log::taggedField("SAFETY", "PICC Master Key", "AUTHENTICATION ONLY");
    log::taggedField("SAFETY", "Card content",
                     erase ? "WILL BE ERASED (unless a protected application is present)" : "TEST APPLICATIONS ONLY");
    log::taggedField("SAFETY", "NV memory", erase ? "CLEAN BASELINE" : "NOT RESET");

    for (const auto &entry : suiteEntries)
        log::taggedField("SAFETY", entry.first, entry.second);
}

std::string DUOXTestCard::applicationName(std::uint32_t aid) const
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

TestApplicationCleanup::TestApplicationCleanup(DUOXTestCard &card, std::vector<std::uint32_t> aids, bool armed)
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

long long TestApplicationCleanup::readFreeMemory(const std::string &moment) noexcept
{
    try
    {
        // FreeMem is a PICC-level command
        card_.authenticatePicc();

        const auto freeMemory = card_.duox()->freeMem();
        log::taggedField("CLEANUP", "Free NV memory " + moment, std::to_string(freeMemory) + " bytes");
        return static_cast<long long>(freeMemory);
    }
    catch (const std::exception &exception) // NOSONAR - read-only diagnostic must never interrupt the cleanup
    {
        log::warn("FreeMem " + moment + " unavailable : " + exception.what());
    }
    catch (...) // NOSONAR - read-only diagnostic must never interrupt the cleanup
    {
        log::warn("FreeMem " + moment + " unavailable : unknown error.");
    }

    return -1;
}

void TestApplicationCleanup::cleanup()
{
    if (!armed_)
        return;

    log::tagged("CLEANUP", "Deleting test application(s) created by this execution...");

    // Diagnostic only (read-only FreeMem) : shows whether DeleteApplication releases NV memory on this card
    const auto freeMemoryBefore = readFreeMemory("before cleanup");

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

    const auto freeMemoryAfter = readFreeMemory("after cleanup");

    if (freeMemoryBefore >= 0 && freeMemoryAfter >= 0)
    {
        const long long released = freeMemoryAfter - freeMemoryBefore;
        log::taggedField("CLEANUP", "NV memory released", std::to_string(released) + " bytes");

        if (released <= 0)
            log::warn("DeleteApplication did not release NV memory : only a full PICC erase reclaims it.");
    }

    if (firstFailure)
        std::rethrow_exception(firstFailure);

    armed_ = false;

    log::tagged("CLEANUP", "Test application cleanup completed.");
}

} // namespace duoxtest
} // namespace basic_test

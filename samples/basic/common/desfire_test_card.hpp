/**
 * \file desfire_test_card.hpp
 * \brief Shared DESFire EV2 / EV3 card management for the basic_desfire* test suites.
 *
 * Same safety model as the DUOX suites (common/duox_test_card.hpp) :
 *  - Only the suite's test applications may be created / deleted
 *  - Protected (pre-provisioned) applications are never modified and forbid a full PICC erase
 *  - The PICC Master Key is only used for authentication, never changed
 *
 * Differences with DUOX : the PICC Master Key of a factory DESFire EV2 / EV3 card is a DES key,
 * and the command object is DESFireEV2ISO7816Commands (DESFireEV3ISO7816Commands on EV3).
 */

#pragma once

#include <common/test_card_safety.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace basic_test
{
namespace desfiretest
{

// ----------------------------------------
// Configuration
// ----------------------------------------

constexpr std::uint32_t PICC_LEVEL_AID = 0x000000;

/**
 * \brief PICC Master Key of the reference DESFire EV2 / EV3 test card : factory default (DES, all zeros).
 *
 * Change it here (once) if the test card is provisioned with another PICC Master Key.
 */
constexpr std::uint8_t DEFAULT_PICC_MASTER_KEY_NO                     = 0;
constexpr char DEFAULT_PICC_MASTER_KEY_HEX[]                          = "00 00 00 00 00 00 00 00";
constexpr logicalaccess::DESFireKeyType DEFAULT_PICC_MASTER_KEY_TYPE = logicalaccess::DF_KEY_DES;

enum class CardPreparationMode
{
    /** \brief Full PICC erase : releases all NV memory (refused when a protected application is present) */
    EraseCard,
    /** \brief Delete only the suite's test applications : NV memory of deleted applications is NOT released */
    DeleteTestApplications
};

enum class DESFireGeneration
{
    EV2,
    EV3
};

struct DESFireCardConfiguration
{
    CardPreparationMode preparationMode = CardPreparationMode::DeleteTestApplications;

    /** \brief Applications owned by the suite : the only applications that may be created / deleted */
    std::vector<Application> testApplications;

    std::uint8_t piccMasterKeyNo                     = DEFAULT_PICC_MASTER_KEY_NO;
    std::string piccMasterKeyHex                     = DEFAULT_PICC_MASTER_KEY_HEX;
    logicalaccess::DESFireKeyType piccMasterKeyType = DEFAULT_PICC_MASTER_KEY_TYPE;
};

/** \brief Builds a DESFire key from its hex representation. */
std::shared_ptr<logicalaccess::DESFireKey> makeKey(const std::string &hex, logicalaccess::DESFireKeyType type,
                                                   std::uint8_t version = 0);

// ----------------------------------------
// Card detection
// ----------------------------------------

/** \brief Returns true when the chip is identified as a DESFire EV2 or EV3 card (DUOX excluded). */
bool isDESFireEV2OrEV3(const std::shared_ptr<logicalaccess::Chip> &chip);

/** \brief Generation of a DESFire EV2 / EV3 chip (throws TestFailure for any other card). */
DESFireGeneration generationOf(const std::shared_ptr<logicalaccess::Chip> &chip);

/** \brief "DESFire EV2" or "DESFire EV3". */
const char *generationName(DESFireGeneration generation);

// ----------------------------------------
// DESFire EV2 / EV3 card
// ----------------------------------------

class DESFireTestCard
{
  public:
    /** \brief Retrieves the command object of the chip (throws TestFailure if it is not a DESFire EV2 / EV3). */
    DESFireTestCard(const std::shared_ptr<logicalaccess::Chip> &chip, DESFireCardConfiguration configuration);

    const DESFireCardConfiguration &configuration() const;
    DESFireGeneration generation() const;
    const std::shared_ptr<logicalaccess::DESFireEV2ISO7816Commands> &commands() const;

    // Selection / authentication
    void selectPicc();
    void selectApplication(std::uint32_t aid);
    /** \brief Selects the PICC and authenticates with the configured PICC Master Key. */
    void authenticatePicc();
    /** \brief Selects the application and authenticates with the given key (AES : EV2 secure messaging). */
    void authenticateApplication(std::uint32_t aid, std::uint8_t keyNo,
                                 const std::shared_ptr<logicalaccess::DESFireKey> &key);

    // Application inventory
    std::vector<unsigned int> applications() const;
    bool applicationExists(std::uint32_t aid) const;
    std::vector<unsigned int> listApplications() const;
    std::vector<Application> protectedApplicationsOnCard() const;
    void requireApplicationAbsent(std::uint32_t aid) const;
    void requireTestApplicationsAbsent() const;

    // Lifecycle (PICC Master Key authentication is performed internally)
    /** \brief Creates a test application with one key of the given type (refuses non test AIDs). */
    void createApplication(std::uint32_t aid, logicalaccess::DESFireKeyType keyType);
    void deleteApplication(std::uint32_t aid);
    void deleteTestApplications();
    void eraseCard();
    void prepare();

    void printSafetyPolicy(const std::vector<std::pair<std::string, std::string>> &suiteEntries = {}) const;

  private:
    bool isTestApplication(std::uint32_t aid) const;
    std::string applicationName(std::uint32_t aid) const;

    DESFireCardConfiguration configuration_;
    std::shared_ptr<logicalaccess::Chip> chip_;
    DESFireGeneration generation_;
    std::shared_ptr<logicalaccess::DESFireEV2ISO7816Commands> commands_;
};

// ----------------------------------------
// Test application cleanup
// ----------------------------------------

/**
 * \brief Deletes the given test applications on cleanup() or on destruction (never throws from the destructor).
 * Every deletion is attempted even if a previous one failed.
 */
class TestApplicationCleanup
{
  public:
    TestApplicationCleanup(DESFireTestCard &card, std::vector<std::uint32_t> aids, bool armed = true);
    ~TestApplicationCleanup();

    TestApplicationCleanup(const TestApplicationCleanup &)            = delete;
    TestApplicationCleanup &operator=(const TestApplicationCleanup &) = delete;

    void arm();
    bool armed() const;
    /** \brief Deletes the applications now (throws the first failure) */
    void cleanup();

  private:
    DESFireTestCard &card_;
    std::vector<std::uint32_t> aids_;
    bool armed_;
};

} // namespace desfiretest
} // namespace basic_test

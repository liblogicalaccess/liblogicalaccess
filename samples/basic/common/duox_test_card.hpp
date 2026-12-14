#pragma once

/**
 * \file duox_test_card.hpp
 * \brief Shared DUOX card management for the basic_duox* / basic_authenticate test suites.
 *
 * Provides :
 *   - DUOX card detection (reader selection / connection : common/test_reader.hpp)
 *   - DUOX command access, selection and authentication (DUOXTestCard)
 *   - card preparation at launch and test-application cleanup (TestApplicationCleanup)
 *
 * Safety model shared by every DUOX suite :
 *   - The PICC Master Key is used for authentication only and is never modified.
 *   - Only the suite's own test applications are created / deleted.
 *   - protectedApplications() (pre-provisioned applications) are NEVER erased, deleted or written.
 *     When one of them is present, the full card erase is refused and preparation falls back to
 *     deleting the suite's test applications only (their NV memory is then NOT released).
 */

#include <common/test_card_safety.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>

namespace basic_test
{
namespace duoxtest
{

// ----------------------------------------
// Configuration
// ----------------------------------------

constexpr std::uint32_t PICC_LEVEL_AID = 0x000000;

constexpr char ZERO_AES128_KEY_HEX[] = "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

/**
 * \brief PICC Master Key of the reference DUOX test card, used by every DUOX suite.
 *
 * Change it here (once) if the test card is provisioned with another PICC Master Key.
 */
constexpr std::uint8_t DEFAULT_PICC_MASTER_KEY_NO = 0;
constexpr char DEFAULT_PICC_MASTER_KEY_HEX[]      = "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00";

enum class CardPreparationMode
{
    /** \brief Full PICC erase : releases all NV memory (refused when a protected application is present) */
    EraseCard,
    /** \brief Delete only the suite's test applications : NV memory of deleted applications is NOT released */
    DeleteTestApplications
};

// Application, protectedApplications() and isProtectedApplication() : common/test_card_safety.hpp

struct DUOXCardConfiguration
{
    CardPreparationMode preparationMode = CardPreparationMode::EraseCard;

    /** \brief Applications owned by the suite : the only applications that may be created / deleted */
    std::vector<Application> testApplications;

    std::uint8_t piccMasterKeyNo = DEFAULT_PICC_MASTER_KEY_NO;
    std::string piccMasterKeyHex = DEFAULT_PICC_MASTER_KEY_HEX;
};

// ----------------------------------------
// Keys
// ----------------------------------------

/** \brief Builds a DESFire key from its hex representation (AES by default). */
std::shared_ptr<logicalaccess::DESFireKey> makeKey(const std::string &hex,
                                                   logicalaccess::DESFireKeyType type = logicalaccess::DF_KEY_AES,
                                                   std::uint8_t version = 0);

// ----------------------------------------
// Card detection
// ----------------------------------------

/** \brief Returns true when the chip is identified as a DUOX card. */
bool isDUOXCard(const std::shared_ptr<logicalaccess::Chip> &chip);

// ----------------------------------------
// DUOX card
// ----------------------------------------

class DUOXTestCard
{
  public:
    /** \brief Retrieves the DESFire / DUOX command objects of the chip (throws TestFailure if one is unavailable). */
    DUOXTestCard(const std::shared_ptr<logicalaccess::Chip> &chip, DUOXCardConfiguration configuration);

    const DUOXCardConfiguration &configuration() const;

    const std::shared_ptr<logicalaccess::Chip> &chip() const;
    const std::shared_ptr<logicalaccess::DESFireCommands> &desfire() const;
    const std::shared_ptr<logicalaccess::DUOXCommands> &duox() const;
    const std::shared_ptr<logicalaccess::DUOXISO7816Commands> &duoxISO7816() const;
    const std::shared_ptr<logicalaccess::DESFireChip> &desfireChip() const;
    std::shared_ptr<logicalaccess::DESFireCrypto> crypto() const;

    // Selection / authentication
    /** \brief Selects the PICC level (AID 0x000000). */
    void selectPicc();
    /** \brief Selects the given application. */
    void selectApplication(std::uint32_t aid);
    /** \brief Selects the PICC and authenticates with the configured PICC Master Key. */
    void authenticatePicc();
    /** \brief Selects the application and authenticates with the given key. */
    void authenticateApplication(std::uint32_t aid, std::uint8_t keyNo,
                                 const std::shared_ptr<logicalaccess::DESFireKey> &key);

    // Application inventory
    /** \brief Returns the AIDs of the applications present on the card. */
    std::vector<unsigned int> applications() const;
    /** \brief Returns true when the application is present on the card. */
    bool applicationExists(std::uint32_t aid) const;
    /** \brief Returns and logs the AIDs present on the card. */
    std::vector<unsigned int> listApplications() const;
    /** \brief Returns the protected applications present on the card. */
    std::vector<Application> protectedApplicationsOnCard() const;
    /** \brief Throws TestFailure when the application is already present (never overwrite an existing application). */
    void requireApplicationAbsent(std::uint32_t aid) const;
    /** \brief Throws TestFailure when one of the configured test applications is already present. */
    void requireTestApplicationsAbsent() const;

    // Lifecycle (PICC Master Key authentication is performed internally)
    /** \brief Deletes a test application (refuses the PICC level and protected applications). */
    void deleteApplication(std::uint32_t aid);
    /** \brief Deletes the configured test applications that are present on the card. */
    void deleteTestApplications();
    /** \brief FormatPICC : erases the whole card (refused when a protected application is present). */
    void eraseCard();

    /** \brief Card preparation at launch : erase or test application deletion (see CardPreparationMode) */
    void prepare();

    /** \brief Prints the DUOX TEST SAFETY POLICY block : common entries followed by the suite-specific ones */
    void printSafetyPolicy(const std::vector<std::pair<std::string, std::string>> &suiteEntries = {}) const;

  private:
    std::string applicationName(std::uint32_t aid) const;

    DUOXCardConfiguration configuration_;
    std::shared_ptr<logicalaccess::Chip> chip_;
    std::shared_ptr<logicalaccess::DESFireCommands> desfire_;
    std::shared_ptr<logicalaccess::DUOXCommands> duox_;
    std::shared_ptr<logicalaccess::DUOXISO7816Commands> duoxISO7816_;
    std::shared_ptr<logicalaccess::DESFireChip> desfireChip_;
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
    TestApplicationCleanup(DUOXTestCard &card, std::vector<std::uint32_t> aids, bool armed = true);
    ~TestApplicationCleanup();

    TestApplicationCleanup(const TestApplicationCleanup &)            = delete;
    TestApplicationCleanup &operator=(const TestApplicationCleanup &) = delete;

    /** \brief Arms the cleanup once the application(s) have been created by this execution */
    void arm();
    /** \brief Returns true when cleanup() / the destructor will delete the applications. */
    bool armed() const;

    /** \brief Deletes the applications now (throws the first failure) */
    void cleanup();

  private:
    /** \brief Read-only FreeMem diagnostic : free bytes, or -1 if unavailable (never throws) */
    long long readFreeMemory(const std::string &moment) noexcept;

    DUOXTestCard &card_;
    std::vector<std::uint32_t> aids_;
    bool armed_;
};

} // namespace duoxtest
} // namespace basic_test

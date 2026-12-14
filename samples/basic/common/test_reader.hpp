#pragma once

/**
 * \file test_reader.hpp
 * \brief Shared reader selection and card connection for the basic_* test suites.
 *
 * Readers are selected by their stable PC/SC name, never by enumeration index.
 * The default names match the reference bench and can be overridden without recompiling :
 *
 *   LLA_TEST_CARD_READER : contactless reader holding the card under test (DESFire, DUOX, NEDAP...)
 *   LLA_TEST_SAM_READER  : contact reader holding the SAM
 */

#include <memory>
#include <string>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>

namespace basic_test
{

constexpr char DEFAULT_READER_PROVIDER[] = "PCSC";

constexpr char DEFAULT_CARD_READER_NAME[] = "HID Global OMNIKEY 5422CL Smartcard Reader 0";
constexpr char DEFAULT_SAM_READER_NAME[]  = "HID Global OMNIKEY 5422 Smartcard Reader 0";

constexpr char CARD_READER_ENVIRONMENT_VARIABLE[] = "LLA_TEST_CARD_READER";
constexpr char SAM_READER_ENVIRONMENT_VARIABLE[]  = "LLA_TEST_SAM_READER";

constexpr unsigned int DEFAULT_CARD_INSERTION_TIMEOUT_MS = 15000;

/** \brief Contactless card reader name : LLA_TEST_CARD_READER if set and not empty, default name otherwise. */
std::string cardReaderName();
/** \brief SAM reader name : LLA_TEST_SAM_READER if set and not empty, default name otherwise. */
std::string samReaderName();

/**
 * \brief PC/SC reader configuration targeting the reader with this exact name.
 *
 * Throws TestFailure, listing the available readers, when no reader has this name.
 */
std::shared_ptr<logicalaccess::ReaderConfiguration> createReaderConfiguration(const std::string &readerName);

/**
 * \brief Card connection on a named reader. The reader is disconnected on destruction.
 *
 * Two-phase on purpose : the reader configuration can be completed (e.g. SAM configuration)
 * between construction and waitForCard().
 */
class CardSession
{
  public:
    /**
     * \brief Selects the reader by name (the reader is not connected yet).
     *
     * \param readerName Exact PC/SC reader name.
     * \param forcedCardType Optional card type forced on the reader unit (e.g. "SAM_AV3", "DESFireEV1").
     */
    explicit CardSession(const std::string &readerName, const std::string &forcedCardType = "");
    ~CardSession();

    CardSession(const CardSession &)            = delete;
    CardSession &operator=(const CardSession &) = delete;

    /** \brief Connects to the reader, waits for a card, connects to it and identifies it */
    void waitForCard(unsigned int insertionTimeoutMs = DEFAULT_CARD_INSERTION_TIMEOUT_MS);

    /** \brief Returns false (with a warning) if the card is still present after the timeout */
    bool waitForRemoval(unsigned int removalTimeoutMs);

    /** \brief Disconnects from the reader (no-op if not connected). */
    void disconnect();

    const std::shared_ptr<logicalaccess::ReaderConfiguration> &configuration() const;
    const std::shared_ptr<logicalaccess::ReaderUnit> &reader() const;
    const std::shared_ptr<logicalaccess::Chip> &chip() const;

  private:
    std::shared_ptr<logicalaccess::ReaderConfiguration> configuration_;
    std::shared_ptr<logicalaccess::ReaderUnit> reader_;
    std::shared_ptr<logicalaccess::Chip> chip_;
    bool connectedToReader_ = false;
};

} // namespace basic_test

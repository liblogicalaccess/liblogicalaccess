/**
 * \file calypsocommands.hpp
 * \brief Calypso card commands.
 */

#ifndef LOGICALACCESS_CALYPSOCOMMANDS_HPP
#define LOGICALACCESS_CALYPSOCOMMANDS_HPP

#include <logicalaccess/cards/calypsosamkeystorage.hpp>
#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsoapplication.hpp>

#include <map>
#include <memory>
#include <vector>

namespace logicalaccess
{
#define CMD_CALYPSO "Calypso"

/**
 * \brief The key of a secure session. Each one gives other rights, set by the card issuer.
 */
enum class CalypsoKeyLevel : unsigned char
{
    PERSONALIZATION = 1, /**< Issuer key: change anything */
    LOAD            = 2, /**< Load key: write contracts, increase counters */
    DEBIT           = 3  /**< Debit key: write events, decrease counters */
};

/**
 * \brief What the card tells when a secure session opens.
 */
struct LLA_CARDS_CALYPSO_API CalypsoSession
{
    /**
     * \brief The number of sessions that the card can still do.
     */
    uint32_t transactionCounter = 0;

    /**
     * \brief Is the previous session ratified? If not, the reader probably lost the card
     * before it could know that this session was done.
     */
    bool previousSessionRatified = true;

    unsigned char kif = 0; /**< Type of the key of the session */
    unsigned char kvc = 0; /**< Version of the key of the session */

    /**
     * \brief Are signatures on 8 bytes, rather than 4?
     */
    bool extendedMode = false;

    /**
     * \brief The record read when opening the session, if one was asked.
     */
    ByteVector record;
};

/**
 * \brief The Calypso card commands.
 *
 * Files are used by their short identifier (SFI), 1 to 30. 0 is the file selected last.
 *
 * Most files can be read freely, but are only changed in a secure session, which requires a
 * Calypso SAM. The card does all the changes of a session when it closes, or none of them. If
 * a command fails during a session, the session is cancelled.
 */
class LLA_CARDS_CALYPSO_API CalypsoCommands : public Commands
{
  public:
    CalypsoCommands()
        : Commands(CMD_CALYPSO)
    {
    }

    explicit CalypsoCommands(std::string ct)
        : Commands(ct)
    {
    }

    /**
     * \brief Select an application. This is needed before any other command, except with a
     * Calypso Prime revision 1.
     * \param aid The name of the application, or its first bytes.
     */
    virtual CalypsoApplication selectApplication(const ByteVector &aid) = 0;

    /**
     * \brief Get the selected application.
     */
    virtual CalypsoApplication getApplication() const = 0;

    /**
     * \brief Select a file and get its properties.
     * \param fileId The identifier (LID) of the file, not the short one.
     */
    virtual CalypsoFile selectFile(unsigned short fileId) = 0;

    /**
     * \brief Get the files of the application. Only some Calypso Prime revision 3 do this.
     */
    virtual std::vector<CalypsoFile> getFiles() = 0;

    /**
     * \brief Get the traceability informations of the card.
     */
    virtual ByteVector getTraceabilityInformation() = 0;

    /**
     * \brief Get a random number of 8 bytes.
     */
    virtual ByteVector getChallenge() = 0;

    /**
     * \brief Read a record.
     * \param record The number of the record, from 1. In a cyclic file, 1 is the last one
     * written.
     * \param length The number of bytes to read, or 0 to read the whole record.
     */
    virtual ByteVector readRecord(unsigned char sfi, unsigned char record,
                                  unsigned char length = 0) = 0;

    /**
     * \brief Read several records with one command.
     * \param length The length of the answer: 2 bytes more than its size for each record. 0
     * reads as many of them as possible.
     * \return The records, by number.
     */
    virtual std::map<unsigned char, ByteVector> readRecords(unsigned char sfi,
                                                            unsigned char firstRecord,
                                                            unsigned char length = 0) = 0;

    /**
     * \brief Replace a record, or its first bytes.
     */
    virtual void updateRecord(unsigned char sfi, unsigned char record,
                              const ByteVector &data) = 0;

    /**
     * \brief Write a record: each bit set in data is set in the record, others are kept.
     */
    virtual void writeRecord(unsigned char sfi, unsigned char record,
                             const ByteVector &data) = 0;

    /**
     * \brief Add a record to a cyclic file, which replaces the oldest one.
     */
    virtual void appendRecord(unsigned char sfi, const ByteVector &data) = 0;

    /**
     * \brief Read a binary file.
     */
    virtual ByteVector readBinary(unsigned char sfi, unsigned short offset, size_t length) = 0;

    /**
     * \brief Replace bytes of a binary file.
     */
    virtual void updateBinary(unsigned char sfi, unsigned short offset,
                              const ByteVector &data) = 0;

    /**
     * \brief Read a counter.
     * \param counter The number of the counter in the file, from 1.
     */
    virtual uint32_t readCounter(unsigned char sfi, unsigned char counter) = 0;

    /**
     * \brief Add a value to a counter.
     * \param newValue Set to the new value of the counter, if the card tells it.
     * \return True if the card tells the new value. Some only do it when the session closes.
     */
    virtual bool increaseCounter(unsigned char sfi, unsigned char counter, uint32_t value,
                                 uint32_t *newValue = nullptr) = 0;

    /**
     * \brief Subtract a value from a counter. See increaseCounter().
     */
    virtual bool decreaseCounter(unsigned char sfi, unsigned char counter, uint32_t value,
                                 uint32_t *newValue = nullptr) = 0;

    /**
     * \brief Add values to several counters of a file. Not all cards can do it.
     * \param values The values, by number of counter.
     * \return The new values, by number of counter.
     */
    virtual std::map<unsigned char, uint32_t>
    increaseCounters(unsigned char sfi, const std::map<unsigned char, uint32_t> &values) = 0;

    /**
     * \brief Subtract values from several counters of a file. See increaseCounters().
     */
    virtual std::map<unsigned char, uint32_t>
    decreaseCounters(unsigned char sfi, const std::map<unsigned char, uint32_t> &values) = 0;

    /**
     * \brief Invalidate the application: it can't be changed until it is rehabilitated.
     */
    virtual void invalidate() = 0;

    /**
     * \brief Make an invalidated application usable again.
     */
    virtual void rehabilitate() = 0;

    /**
     * \brief Open a secure session.
     * \param level The key of the session.
     * \param storage The SAM that has the key. If it is empty, the SAM is the one of the
     * CalypsoSAMKeyStorageContext without a name.
     * \param sfi, record A record to read at the same time, to be faster, or 0.
     */
    virtual CalypsoSession
    openSecureSession(CalypsoKeyLevel level,
                      std::shared_ptr<CalypsoSAMKeyStorage> storage = nullptr,
                      unsigned char sfi = 0, unsigned char record = 0) = 0;

    /**
     * \brief Close the secure session: the card checks the reader and does all the changes,
     * then its signature is checked.
     * \param ratify Ratify the session at once. If false, the session is only ratified by the
     * next command, see ratify().
     * \throw CardException If the card refuses the session: nothing is changed.
     * \throw LibLogicalAccessException If the signature of the card is wrong, or can't be
     * checked. The card may not be genuine, but it has done the changes.
     */
    virtual void closeSecureSession(bool ratify = true) = 0;

    /**
     * \brief Tell the card that the end of the session was received.
     */
    virtual void ratify() = 0;

    /**
     * \brief Cancel the secure session, if one is open: nothing is changed.
     */
    virtual void cancelSecureSession() = 0;

    virtual bool isSecureSessionOpen() const = 0;
};
}

#endif /* LOGICALACCESS_CALYPSOCOMMANDS_HPP */

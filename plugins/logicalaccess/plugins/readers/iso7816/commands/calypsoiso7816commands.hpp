/**
 * \file calypsoiso7816commands.hpp
 * \brief Calypso ISO7816 commands.
 */

#ifndef LOGICALACCESS_CALYPSOISO7816COMMANDS_HPP
#define LOGICALACCESS_CALYPSOISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/calypso/calypsocommands.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{
class CalypsoSAMChip;

#define CMD_CALYPSOISO7816 "CalypsoISO7816"

/**
 * \brief The Calypso card commands, for an ISO7816 reader.
 */
class LLA_READERS_ISO7816_API CalypsoISO7816Commands : public CalypsoCommands
{
  public:
    CalypsoISO7816Commands();

    CalypsoApplication selectApplication(const ByteVector &aid) override;
    CalypsoApplication getApplication() const override;
    CalypsoFile selectFile(unsigned short fileId) override;
    std::vector<CalypsoFile> getFiles() override;
    ByteVector getTraceabilityInformation() override;
    ByteVector getChallenge() override;

    ByteVector readRecord(unsigned char sfi, unsigned char record,
                          unsigned char length = 0) override;
    std::map<unsigned char, ByteVector> readRecords(unsigned char sfi,
                                                    unsigned char firstRecord,
                                                    unsigned char length = 0) override;
    void updateRecord(unsigned char sfi, unsigned char record,
                      const ByteVector &data) override;
    void writeRecord(unsigned char sfi, unsigned char record,
                     const ByteVector &data) override;
    void appendRecord(unsigned char sfi, const ByteVector &data) override;

    ByteVector readBinary(unsigned char sfi, unsigned short offset, size_t length) override;
    void updateBinary(unsigned char sfi, unsigned short offset,
                      const ByteVector &data) override;

    uint32_t readCounter(unsigned char sfi, unsigned char counter) override;
    bool increaseCounter(unsigned char sfi, unsigned char counter, uint32_t value,
                         uint32_t *newValue = nullptr) override;
    bool decreaseCounter(unsigned char sfi, unsigned char counter, uint32_t value,
                         uint32_t *newValue = nullptr) override;
    std::map<unsigned char, uint32_t>
    increaseCounters(unsigned char sfi,
                     const std::map<unsigned char, uint32_t> &values) override;
    std::map<unsigned char, uint32_t>
    decreaseCounters(unsigned char sfi,
                     const std::map<unsigned char, uint32_t> &values) override;

    void invalidate() override;
    void rehabilitate() override;

    CalypsoSession openSecureSession(CalypsoKeyLevel level,
                                     std::shared_ptr<CalypsoSAMKeyStorage> storage = nullptr,
                                     unsigned char sfi    = 0,
                                     unsigned char record = 0) override;
    void closeSecureSession(bool ratify = true) override;
    void ratify() override;
    void cancelSecureSession() override;

    bool isSecureSessionOpen() const override
    {
        return session_ != nullptr;
    }

  protected:
    /**
     * \brief Get the connected SAM of a key storage.
     */
    virtual std::shared_ptr<CalypsoSAMChip>
    getSAMChip(const CalypsoSAMKeyStorage &storage) const;

  private:
    /// What is needed to sign the session.
    struct SessionState
    {
        std::shared_ptr<CalypsoSAMChip> sam;
        bool extendedMode = false;
        unsigned char kif = 0;
        unsigned char kvc = 0;
        ByteVector opening;            // Answer to the opening of the session
        std::vector<ByteVector> digest; // Commands, each one followed by its answer
    };

    /// Le is not sent.
    static constexpr int NO_LE = -1;

    /**
     * \brief Send a command, that is part of the session if one is open.
     */
    ISO7816Response send(unsigned char ins, unsigned char p1, unsigned char p2,
                         const ByteVector &data = {}, int le = NO_LE);

    /**
     * \brief Send a command as it is, and get its whole answer.
     */
    ISO7816Response transmit(const ByteVector &command);

    void sendRecord(unsigned char ins, unsigned char sfi, unsigned char record,
                    const ByteVector &data);
    bool changeCounter(unsigned char ins, unsigned char sfi, unsigned char counter,
                       uint32_t value, uint32_t *newValue);
    std::map<unsigned char, uint32_t>
    changeCounters(unsigned char ins, unsigned char sfi,
                   const std::map<unsigned char, uint32_t> &values);
    ByteVector makeOpening(const CalypsoApplication &application, CalypsoKeyLevel level,
                           bool extendedMode, const ByteVector &challenge, unsigned char sfi,
                           unsigned char record) const;

    unsigned char getClassByte() const;
    std::shared_ptr<ISO7816ReaderCardAdapter> getAdapter() const;

    std::shared_ptr<CalypsoApplication> application_;
    std::shared_ptr<SessionState> session_;
};
}

#endif /* LOGICALACCESS_CALYPSOISO7816COMMANDS_HPP */

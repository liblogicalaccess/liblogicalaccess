/**
 * \file aliroiso7816commands.hpp
 * \brief Aliro ISO7816 commands.
 */

#ifndef LOGICALACCESS_ALIROISO7816COMMANDS_HPP
#define LOGICALACCESS_ALIROISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/aliro/alirocommands.hpp>
#include <logicalaccess/plugins/cards/aliro/alirotlv.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

#include <functional>

namespace logicalaccess
{
namespace aliro
{
struct KeyPair;
struct Transaction;
}

#define CMD_ALIROISO7816 "AliroISO7816"

/**
 * \brief The Aliro commands, for an ISO7816 reader.
 */
class LLA_READERS_ISO7816_API AliroISO7816Commands : public AliroCommands
{
  public:
    AliroISO7816Commands();
    ~AliroISO7816Commands() override;

    AliroApplication selectApplication() override;
    AliroCredential
    authenticate(const AliroReaderIdentity &identity,
                 const AliroAuthenticationOptions &options = AliroAuthenticationOptions()) override;
    ByteVector readMailbox(unsigned short offset, unsigned short length) override;
    void writeMailbox(unsigned short offset, const ByteVector &data) override;
    std::vector<AliroDocument>
    requestDocuments(const std::string &type,
                     const std::vector<std::string> &elements) override;
    void finish(AliroReaderStatus status) override;

  protected:
    /**
     * \brief Create the ephemeral keys and the random identifier of a transaction. The tests
     * replace them.
     */
    virtual aliro::KeyPair createEphemeralKeys() const;
    virtual ByteVector createTransactionIdentifier() const;

  private:
    struct Session;

    std::shared_ptr<ISO7816ReaderCardAdapter> getAdapter() const;

    /// Do a part of the transaction. An error ends it.
    void run(const std::function<void()> &part);
    void abort();

    /// Send a command of any length and get its whole answer.
    ByteVector transmit(unsigned char cla, unsigned char ins, const ByteVector &data);
    /// Use the secure channel. The answer is the data that were read.
    ByteVector exchange(const ByteVector &data);

    void sendAuth0(aliro::Transaction &transaction, bool fast, ByteVector &cryptogram);
    bool authenticateFast(const aliro::Transaction &transaction, const ByteVector &cryptogram,
                          const AliroAuthenticationOptions &options,
                          AliroCredential &credential);
    void authenticateStandard(const aliro::Transaction &transaction,
                              const ByteVector &ephemeralPrivateKey,
                              const ByteVector &certificate,
                              const std::shared_ptr<P256Key> &privateKey,
                              const AliroAuthenticationOptions &options,
                              AliroCredential &credential);
    static void readStatus(const std::vector<aliro::TLVData> &data,
                           AliroCredential &credential);
    void startStepUp();
    void checkMailbox(unsigned short right) const;

    std::unique_ptr<Session> session_;
};
}

#endif /* LOGICALACCESS_ALIROISO7816COMMANDS_HPP */

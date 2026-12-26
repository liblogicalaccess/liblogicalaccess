/**
 * \file globalplatformiso7816commands.hpp
 * \brief GlobalPlatform ISO7816 commands.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMISO7816COMMANDS_HPP
#define LOGICALACCESS_GLOBALPLATFORMISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/globalplatform/globalplatformcommands.hpp>
#include <logicalaccess/plugins/cards/globalplatform/jcopcommands.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{
namespace globalplatform
{
class SecureChannel;
}

#define CMD_GLOBALPLATFORMISO7816 "GlobalPlatformISO7816"
#define CMD_JCOPISO7816 "JCOPISO7816"

/**
 * \brief The GlobalPlatform commands, for an ISO7816 reader.
 *
 * They examine the status of the card: the adapter must not have a result checker.
 */
class LLA_READERS_ISO7816_API GlobalPlatformISO7816Commands
    : public GlobalPlatformCommands
{
  public:
    GlobalPlatformISO7816Commands();
    explicit GlobalPlatformISO7816Commands(std::string ct);
    ~GlobalPlatformISO7816Commands() override;

    void selectSecurityDomain(const ByteVector &aid = ByteVector()) override;
    GlobalPlatformCardInfo getCardInformation() override;
    std::vector<GlobalPlatformKeyInfo> getKeyInformation() override;
    void openSecureChannel(const GlobalPlatformKeySet &keys,
                           const GlobalPlatformChannelOptions &options =
                               GlobalPlatformChannelOptions()) override;
    void closeSecureChannel() override;
    bool isSecureChannelOpen() const override;
    GlobalPlatformEntry getMainSecurityDomain() override;
    std::vector<GlobalPlatformEntry> getApplets() override;
    std::vector<GlobalPlatformEntry> getPackages() override;
    GlobalPlatformReceipt loadPackage(
        const CapFile &package,
        const GlobalPlatformLoadOptions &options = GlobalPlatformLoadOptions()) override;
    GlobalPlatformReceipt installApplet(const ByteVector &package,
                                        const ByteVector &applet,
                                        const GlobalPlatformInstallOptions &options =
                                            GlobalPlatformInstallOptions()) override;
    GlobalPlatformReceipt
    remove(const ByteVector &aid, bool withApplets = false,
           const GlobalPlatformToken &token = GlobalPlatformToken()) override;
    GlobalPlatformReceipt
    createSecurityDomain(const ByteVector &aid,
                         const GlobalPlatformInstallOptions &options =
                             GlobalPlatformInstallOptions()) override;
    GlobalPlatformReceipt changeSecurityDomain(
        const ByteVector &aid, const ByteVector &securityDomain,
        const GlobalPlatformToken &token = GlobalPlatformToken()) override;
    void setLocked(const ByteVector &aid, bool isLocked) override;
    void
    personalize(const ByteVector &applet, const std::vector<ByteVector> &blocks,
                GlobalPlatformDataFormat format = GlobalPlatformDataFormat::UNSPECIFIED,
                bool areEncrypted               = false) override;
    ByteVector encryptSecret(const ByteVector &data) override;
    void putKeys(const GlobalPlatformKeySet &keys,
                 unsigned char replacedVersion) override;
    void putTokenKey(const std::shared_ptr<Key> &key, bool isReplaced = false) override;
    void putReceiptKey(const std::shared_ptr<GlobalPlatformKey> &key,
                       bool isReplaced = false) override;

  protected:
    /**
     * \brief Create the random challenge of a secure channel. The tests replace it.
     * \param size 8 or 16 bytes.
     */
    virtual ByteVector createChallenge(size_t size) const;

    /**
     * \brief Keep the card for this program until the returned object is destroyed.
     */
    virtual std::shared_ptr<void> lockCard() const;

    struct Answer
    {
        ByteVector data;
        unsigned short status = 0;
    };

    /**
     * \brief Send a command, in the secure channel if it is open, and get its whole
     * answer.
     * \param command CLA, INS, P1, P2, and the data without their length.
     */
    Answer transmit(const ByteVector &command, bool hasAnswer = true);

  private:
    /// Send a complete command.
    Answer send(const ByteVector &apdu) const;
    /// Same as transmit(), but any error of the card throws.
    ByteVector execute(const std::string &action, const ByteVector &command,
                       bool hasAnswer = true);
    /// The data object, or nothing if the card doesn't have it.
    ByteVector getData(unsigned short tag);
    std::vector<GlobalPlatformEntry> getStatus(unsigned char type,
                                               bool isOptional = false);
    void requireSecureChannel() const;
    /// Add a secret key to a PUT KEY command, and what the card must confirm.
    void appendSecretKey(ByteVector &command, ByteVector &confirmation,
                         const std::shared_ptr<GlobalPlatformKey> &key) const;
    void putKey(const ByteVector &command, const ByteVector &confirmation);
    /// Bind the storage of a key, and derive it if it is a master key.
    std::shared_ptr<GlobalPlatformKey>
    prepareKey(const std::shared_ptr<GlobalPlatformKey> &key, unsigned char number) const;
    GlobalPlatformKeySet prepareKeys(const GlobalPlatformKeySet &keys) const;

    std::unique_ptr<globalplatform::SecureChannel> channel_;
    std::shared_ptr<void> lock_;
    ByteVector diversificationData_; /**< Given by the card for the open channel */
    ByteVector securityDomain_;      /**< The selected one */
};

/**
 * \brief The commands of a JCOP card, for an ISO7816 reader.
 */
class LLA_READERS_ISO7816_API JCOPISO7816Commands : public GlobalPlatformISO7816Commands,
                                                    public JCOPCommands
{
  public:
    JCOPISO7816Commands();

    JCOPIdentification identify() override;
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMISO7816COMMANDS_HPP */

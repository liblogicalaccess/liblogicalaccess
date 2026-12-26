/**
 * \file globalplatformcommands.hpp
 * \brief GlobalPlatform commands.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMCOMMANDS_HPP
#define LOGICALACCESS_GLOBALPLATFORMCOMMANDS_HPP

#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/cards/globalplatform/capfile.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformkey.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformreceipt.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformtypes.hpp>

namespace logicalaccess
{
class P256Key;

#define CMD_GLOBALPLATFORM "GlobalPlatform"

/**
 * \brief The commands to manage the applets of a smart card.
 *
 * Most of them need a secure channel: see openSecureChannel(). It is closed by a command
 * of this class that selects something else, and by a communication or security error. It
 * must also be closed before another object uses the card, to select an applet for
 * example.
 *
 * In a security domain with the "delegated management" privilege, the operations that
 * have a token need it, and return the receipt of the card if it gives one. Otherwise,
 * they must not have a token.
 */
class LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformCommands : public Commands
{
  public:
    explicit GlobalPlatformCommands(std::string ct)
        : Commands(ct)
    {
    }

    GlobalPlatformCommands()
        : Commands(CMD_GLOBALPLATFORM)
    {
    }

    /**
     * \brief Select the security domain that manages the applets.
     * \param aid By default, the main one of the card.
     */
    virtual void selectSecurityDomain(const ByteVector &aid = ByteVector()) = 0;

    /**
     * \brief Get what the card says of itself. No key is needed.
     */
    virtual GlobalPlatformCardInfo getCardInformation() = 0;

    /**
     * \brief Get the versions and the types of the management keys. Most cards don't need
     * a key for this.
     */
    virtual std::vector<GlobalPlatformKeyInfo> getKeyInformation() = 0;

    /**
     * \brief Authenticate with the management keys, to use the next commands.
     *
     * A card can be blocked for ever after a few wrong attempts. There is a single
     * attempt for each call. The card proves first that it has the same keys: if it
     * doesn't, nothing more is sent.
     *
     * On PC/SC readers, no other program can use the card until the channel is closed.
     * Windows resets the card if nothing is sent to it during five seconds.
     */
    virtual void openSecureChannel(
        const GlobalPlatformKeySet &keys,
        const GlobalPlatformChannelOptions &options = GlobalPlatformChannelOptions()) = 0;

    /**
     * \brief Forget the session keys, and let the other programs use the card.
     */
    virtual void closeSecureChannel() = 0;

    virtual bool isSecureChannelOpen() const = 0;

    /**
     * \brief Get the main security domain.
     */
    virtual GlobalPlatformEntry getMainSecurityDomain() = 0;

    /**
     * \brief Get the applets that are installed, and the other security domains.
     */
    virtual std::vector<GlobalPlatformEntry> getApplets() = 0;

    /**
     * \brief Get the packages that are loaded.
     */
    virtual std::vector<GlobalPlatformEntry> getPackages() = 0;

    /**
     * \brief Load a package. Its applets must then be installed.
     *
     * If this is interrupted, the card forgets the beginning of the package.
     */
    virtual GlobalPlatformReceipt loadPackage(
        const CapFile &package,
        const GlobalPlatformLoadOptions &options = GlobalPlatformLoadOptions()) = 0;

    /**
     * \brief Create an applet from a loaded package, ready to be selected.
     * \param package The AID of the package.
     * \param applet The AID of the applet in the package.
     */
    virtual GlobalPlatformReceipt installApplet(
        const ByteVector &package, const ByteVector &applet,
        const GlobalPlatformInstallOptions &options = GlobalPlatformInstallOptions()) = 0;

    /**
     * \brief Delete an applet and its data, or a package. This can't be undone.
     * \param withApplets Also delete the applets of the package. Otherwise, the card
     * refuses to delete a package that has some.
     */
    virtual GlobalPlatformReceipt
    remove(const ByteVector &aid, bool withApplets = false,
           const GlobalPlatformToken &token = GlobalPlatformToken()) = 0;

    /**
     * \brief Create a security domain, for another company for example.
     *
     * It has no keys. Select it, open a secure channel with the keys of the security
     * domain that created it, then write its own keys with putKeys().
     * \param aid The AID to select it with.
     * \param options With the privileges, such as GP_PRIVILEGE_DELEGATED_MANAGEMENT. The
     * one of security domains is always added.
     */
    virtual GlobalPlatformReceipt createSecurityDomain(
        const ByteVector &aid,
        const GlobalPlatformInstallOptions &options = GlobalPlatformInstallOptions()) = 0;

    /**
     * \brief Give an applet, a package or a security domain to another security domain,
     * that then manages it.
     *
     * The security domain that has it must be selected. This can be impossible to undo:
     * only the new one can give it back.
     * \param securityDomain The new one. A security domain that is given to itself
     * doesn't depend on another one anymore.
     */
    virtual GlobalPlatformReceipt
    changeSecurityDomain(const ByteVector &aid, const ByteVector &securityDomain,
                         const GlobalPlatformToken &token = GlobalPlatformToken()) = 0;

    /**
     * \brief Lock an applet, so that it can't be selected, or unlock it.
     */
    virtual void setLocked(const ByteVector &aid, bool isLocked) = 0;

    /**
     * \brief Send data to an applet, to personalize it. It must be made for this.
     * \param applet Its AID, or nothing to send the data to the security domain.
     * \param blocks Each one is sent in a command: 239 bytes at most, or 223 if
     * the card uses MACs of 16 bytes.
     * \param areEncrypted Tell the applet that they were encrypted with encryptSecret().
     */
    virtual void
    personalize(const ByteVector &applet, const std::vector<ByteVector> &blocks,
                GlobalPlatformDataFormat format = GlobalPlatformDataFormat::UNSPECIFIED,
                bool areEncrypted               = false) = 0;

    /**
     * \brief Encrypt secrets for personalize(), with the DEK key.
     * \param data A number of whole blocks: 8 bytes with 3DES keys, 16 bytes with AES
     * keys.
     */
    virtual ByteVector encryptSecret(const ByteVector &data) = 0;

    /**
     * \brief Write new management keys. If they are lost, the card can't be managed
     * anymore.
     *
     * The card and this function both check that the keys were received well. Their
     * storage must be able to export them, or their diversification method to derive
     * them.
     * \param keys The new keys, with their version: 1 to 127.
     * \param replacedVersion The version of the keys to replace, that must have the same
     * type. 0 to add keys: this also replaces the first keys that a new card has, and it
     * is the way to change from 3DES to AES.
     */
    virtual void putKeys(const GlobalPlatformKeySet &keys,
                         unsigned char replacedVersion) = 0;

    /**
     * \brief Write the key that the card checks the tokens with: version 0x70. The
     * selected security domain must have the privilege for this, as the main one usually
     * has.
     * \param key A P256Key, of which only the public key is used, or a GlobalPlatformKey
     * for AES, that its storage must be able to export.
     * \param isReplaced Whether the card already has such a key. It must have the same
     * type.
     */
    virtual void putTokenKey(const std::shared_ptr<Key> &key,
                             bool isReplaced = false) = 0;

    /**
     * \brief Write the AES key that the card signs the receipts with: version 0x71. See
     * putTokenKey().
     */
    virtual void putReceiptKey(const std::shared_ptr<GlobalPlatformKey> &key,
                               bool isReplaced = false) = 0;
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMCOMMANDS_HPP */

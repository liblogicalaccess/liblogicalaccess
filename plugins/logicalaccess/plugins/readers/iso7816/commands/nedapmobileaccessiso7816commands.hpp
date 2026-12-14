#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <logicalaccess/plugins/cards/desfire/desfirelocation.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816response.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesscommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{

#define CMD_NEDAP_MOBILE_ACCESS_ISO7816 "NedapMobileAccessISO7816"

/**
 * \brief NEDAP Mobile Access commands over ISO7816-wrapped DESFire native commands.
 *
 * Secure messaging follows DESFire EV1 AES : every command issued after authentication chains the session IV
 * through a CMAC of the command, and encrypted responses carry a CRC32 over data || status.
 */
class LLA_READERS_ISO7816_API NedapMobileAccessISO7816Commands : public NedapMobileAccessCommands
{
  public:
    NedapMobileAccessISO7816Commands();
    explicit NedapMobileAccessISO7816Commands(std::string cmdtype);

    ~NedapMobileAccessISO7816Commands() override = default;

    NedapMobileAccessISO7816Commands(const NedapMobileAccessISO7816Commands &)            = delete;
    NedapMobileAccessISO7816Commands &operator=(const NedapMobileAccessISO7816Commands &) = delete;

    std::shared_ptr<ISO7816Commands> getISO7816Commands() const override;

    ByteVector selectISOApplication(const ByteVector &dfName) override;

    NedapCredential readCredential() override;
    NedapCredential readCredential(const NedapConfiguration &configuration) override;

    void authenticateAES(std::uint8_t keyNumber, const ByteVector &key) override;

    NedapUserAuthenticationStatus requestUserAuthentication() override;

    void endTransaction() override;

  protected:
    ISO7816Response sendNativeCommand(unsigned char instruction, const ByteVector &data) const override;

  private:
    std::shared_ptr<ISO7816ReaderCardAdapter> getISO7816ReaderCardAdapter() const;

    // ----------------------------------------
    // Transaction
    // ----------------------------------------

    void ensureTransactionActive() const;

    /**
     * \brief Drops any previous session and starts a new wallet transaction.
     */
    void beginTransaction();

    void selectNativeApplication(const ByteVector &aid, const char *errorMessage);

    /**
     * \brief Selects the DESFire master application, which closes the wallet transaction, then clears local state.
     */
    void closeCardTransaction();

    /**
     * \brief Best-effort transaction close used on error paths. Never throws.
     */
    void abortCardTransaction() noexcept;

    // ----------------------------------------
    // Wallet flows
    // ----------------------------------------

    /**
     * \brief Selects and authenticates the Google credential application.
     *
     * \return false when user authentication is pending and the credential must not be read.
     */
    bool authenticateGoogleCredential(NedapCredential &credential);

    /**
     * \brief Selects and authenticates the Apple credential application.
     *
     * The wallet credential must already be selected by the reader through ECP.
     *
     * \return Always true : Apple Wallet authenticates the user before presenting the credential.
     */
    bool authenticateAppleCredential(NedapCredential &credential);

    /**
     * \brief Resolves the configured credential AID and records it in the credential.
     */
    ByteVector assignCredentialApplicationId(NedapCredential &credential) const;

    EncryptionMode getCredentialCommunicationMode() const;

    // ----------------------------------------
    // DESFire data exchange
    // ----------------------------------------

    /**
     * \brief Sends a native command and collects every additional frame, up to maximumLength bytes.
     *
     * errorMessage names the NEDAP operation in any card or status error.
     */
    ByteVector receiveAllFrames(unsigned char instruction, const ByteVector &data, std::size_t maximumLength,
                                const char *errorMessage) const;

    ByteVector readData(std::uint8_t fileNumber, std::size_t length, EncryptionMode communicationMode);

    ByteVector readCardUID();

    /**
     * \brief Computes the CMAC of a command, which is the IV for the matching response.
     */
    ByteVector calculateCommandIV(const ByteVector &command) const;

    /**
     * \brief Verifies a MAC-protected response and advances the session IV.
     */
    ByteVector verifyMacResponse(const ByteVector &command, const ByteVector &response, std::size_t length);

    /**
     * \brief Decrypts an encrypted response, verifies CRC32 and padding, and advances the session IV.
     */
    ByteVector decryptResponse(const ByteVector &command, const ByteVector &response, std::size_t length);

    // ----------------------------------------
    // Key diversification
    // ----------------------------------------

    ByteVector calculateDiversifiedKey(const NedapAes128Key &diversificationKey,
                                       const ByteVector &diversificationInput) const;
};

} // namespace logicalaccess

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <logicalaccess/cards/commands.hpp>

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapcredential.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefci.hpp>

#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816response.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

#define CMD_NEDAP_MOBILE_ACCESS "NedapMobileAccess"

class ISO7816Commands;
class NedapMobileAccessChip;

// ------------------------------------------------------------
// Command class
// ------------------------------------------------------------

/**
 * \brief Abstract command interface for NEDAP Mobile Access.
 *
 * This class defines the platform independent command API.
 *
 * Concrete reader implementations are responsible for :
 * - ISO7816 communication.
 * - DESFire native command wrapping.
 * - AES authentication.
 * - Secure messaging.
 * - Wallet-specific protocol execution.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapMobileAccessCommands : public Commands
{
  public:
    NedapMobileAccessCommands();
    explicit NedapMobileAccessCommands(std::string cmdtype);

    virtual ~NedapMobileAccessCommands();

    NedapMobileAccessCommands(const NedapMobileAccessCommands &)            = delete;
    NedapMobileAccessCommands &operator=(const NedapMobileAccessCommands &) = delete;

    virtual std::shared_ptr<ISO7816Commands> getISO7816Commands() const = 0;

    std::shared_ptr<NedapMobileAccessChip> getNedapMobileAccessChip() const;

    // ----------------------------------------
    // Configuration
    // ----------------------------------------

    void setConfiguration(const NedapConfiguration &configuration);

    const NedapConfiguration &getConfiguration() const;

    void resetConfiguration();

    void validateConfiguration() const;

    void validateConfiguration(const NedapConfiguration &configuration) const;

    // ----------------------------------------
    // Credential reading
    // ----------------------------------------

    /**
     * \brief Reads a NEDAP Mobile Access credential.
     *
     * Uses the currently configured reader settings.
     *
     * \return Retrieved credential.
     */
    virtual NedapCredential readCredential() = 0;

    /**
     * \brief Reads a NEDAP Mobile Access credential.
     *
     * Uses the supplied configuration.
     *
     * \param configuration Customer-specific configuration.
     *
     * \return Retrieved credential.
     */
    virtual NedapCredential readCredential(const NedapConfiguration &configuration) = 0;

    // ----------------------------------------
    // ISO7816 / DESFire commands
    // ----------------------------------------

    /**
     * \brief Selects an ISO7816 application using its DF name.
     *
     * Google Wallet only : Apple Wallet credentials are selected by the reader through ECP.
     *
     * \param dfName ISO7816 application DF name.
     *
     * \return SELECT response data.
     */
    virtual ByteVector selectISOApplication(const ByteVector &dfName) = 0;

    /**
     * \brief Performs DESFire AES authentication.
     *
     * Handles authentication exchange and session key establishment.
     *
     * \param keyNumber DESFire key number.
     * \param key AES-128 authentication key.
     */
    virtual void authenticateAES(std::uint8_t keyNumber, const ByteVector &key) = 0;

   /**
     * \brief Requests user authentication from the mobile device.
     *
     * Google Wallet only (EA command) : Apple Wallet authenticates the user before presenting the credential.
     *
     * \return Result of the authentication request.
     */
    virtual NedapUserAuthenticationStatus requestUserAuthentication() = 0;

    virtual void endTransaction() = 0;

    // ----------------------------------------
    // Application identifiers
    // ----------------------------------------

    ByteVector getApplicationId(NedapCredentialApplication application) const;

    ByteVector getRandomApplicationId() const;

    ByteVector getCredentialApplicationId() const;

    // ----------------------------------------
    // File information
    // ----------------------------------------

    std::uint8_t getRandomDataFileNumber() const;

    std::size_t getRandomDataLength() const;

    std::uint8_t getFileNumber(NedapCredentialFormat format) const;

    // ----------------------------------------
    // Transaction state
    // ----------------------------------------

    bool isTransactionActive() const;

    bool isAuthenticated() const;

    NedapTransactionState getTransactionState() const;

    /**
     * \brief Clears authentication-related local state.
     *
     * Does not send any command to the card.
     */
    void clearAuthenticationState();

    // ----------------------------------------
    // Google FCI cache
    // ----------------------------------------

    /**
     * \brief Indicates whether a Google FCI is available.
     */
    bool hasLastFCI() const;

    /**
     * \brief Returns the last parsed Google FCI.
     */
    const NedapGoogleFCI *getLastFCI() const;

    /**
     * \brief Clears the cached Google FCI.
     */
    void clearLastFCI();

  protected:

    virtual ISO7816Response sendNativeCommand(unsigned char instruction, const ByteVector &data) const = 0;

    // ----------------------------------------
    // Internal state management
    // ----------------------------------------

    void setAuthenticated(bool authenticated);

    void setTransactionActive(bool active);

    void setTransactionState(NedapTransactionState state);

    void setLastFCI(const NedapGoogleFCI &fci);

    /**
     * \brief Clears authentication, cached FCI and transaction state.
     */
    void resetSessionState();

    // ----------------------------------------
    // Secure messaging session
    // ----------------------------------------

    /**
     * \brief Installs the session key and IV of a successful authentication.
     * The previous values are wiped. Both are wiped again by clearAuthenticationState().
     */
    void setSessionKeys(const ByteVector &sessionKey, const ByteVector &sessionIV);

    /**
     * \brief Advances the secure messaging IV (previous value wiped).
     */
    void setSessionIV(const ByteVector &sessionIV);

    const ByteVector &getSessionKey() const;

    const ByteVector &getSessionIV() const;

  private:
    // ----------------------------------------
    // Internal members
    // ----------------------------------------

    NedapConfiguration configuration_;
    NedapGoogleFCI lastFCI_;

    ByteVector sessionKey_;
    ByteVector sessionIV_;

    bool authenticated_;
    bool transactionActive_;
    bool hasLastFCI_;

    NedapTransactionState transactionState_;
};

} // namespace logicalaccess
#pragma once

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/apple/nedapappleconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgoogleconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Customer-specific NEDAP Mobile Access configuration.
 *
 * Contains common wallet configuration and platform-specific configuration.
 * 
 * Only the configuration corresponding to the selected wallet platform is required to be valid.
 *
 * Cryptographic material must never be logged or persisted without an appropriate protection mechanism.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapConfiguration
{
  public:
    /**
     * \brief Constructs a configuration with default values.
     */
    NedapConfiguration();

    /**
     * \brief Validate the complete configuration.
     *
     * Only the configuration associated with the selected wallet platform is validated.
     *
     * \throws LibLogicalAccessException if the configuration is invalid.
     */
    void validate() const;

    bool operator==(const NedapConfiguration &other) const;
    bool operator!=(const NedapConfiguration &other) const;
    
    // Common configuration

    NedapWalletType walletType = NedapWalletType::Unknown;             // Wallet platform
    NedapCredentialUsage usage = NedapCredentialUsage::Express;        // Express or device-user-authenticated credential
    NedapCredentialApplication application = NedapCredentialApplication::CredentialExpress;
    NedapCredentialFormat outputFormat = NedapCredentialFormat::BCD;   // Requested card number representation.

    NedapAuthenticationMode authenticationMode = NedapAuthenticationMode::Diversified;

    // Platform-specific configuration

    NedapAppleConfiguration apple;
    NedapGoogleConfiguration google;
};

} // namespace logicalaccess
#pragma once

#include <logicalaccess/plugins/cards/desfire/desfirelocation.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Apple Wallet configuration for NEDAP Mobile Access.
 *
 * Contains customer-specific Apple Wallet parameters.
 *
 * Keys are stored as raw AES-128 values : they must never be logged or persisted without protection.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapAppleConfiguration
{
  public:

    NedapAppleConfiguration();

    /**
     * \brief Validate the Apple configuration.
     *
     * \throws LibLogicalAccessException if mandatory configuration parameters are missing.
     */
    void validate(NedapAuthenticationMode authenticationMode) const;

    bool operator==(const NedapAppleConfiguration &other) const;
    bool operator!=(const NedapAppleConfiguration &other) const;

    // ----------------------------------------
    // Apple Wallet parameters
    // ----------------------------------------

    /**
     * \brief Terminal Capabilities Identifier.
     *
     * Exactly three bytes for the supported NEDAP profile.
     *
     * Sent by the reader in its ECP frame during the RF polling loop, before the device is activated.
     * ECP is a reader prerequisite : the NEDAP commands never send the TCI themselves.
     */
    NedapAppleTCI terminalCapabilitiesIdentifier{};

    // ----------------------------------------
    // Cryptographic key references
    // ----------------------------------------

    /**
     * \brief AES-128 key of the random-data application (F056C0). Required for diversified authentication only.
     */
    NedapAes128Key randomKeyReference{};

    /**
     * \brief AES-128 diversification key (AN10922). Required for diversified authentication only.
     */
    NedapAes128Key diversificationKeyReference{};

    /**
     * \brief Static AES-128 authentication key used when diversification is disabled.
     */
    NedapAes128Key authenticationKeyReference{};

    /**
     * \brief DESFire secure-communication mode used for credential and random-data reads.
     */
    EncryptionMode communicationMode = EncryptionMode::CM_UNKNOWN;
};

} // namespace logicalaccess
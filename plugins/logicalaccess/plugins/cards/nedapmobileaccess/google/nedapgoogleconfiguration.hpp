#pragma once

#include <cstdint>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelocation.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Google Wallet configuration for NEDAP Mobile Access.
 *
 * Contains Google Wallet-specific parameters.
 *
 * Keys are stored as raw AES-128 values : they must never be logged or persisted without protection.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleConfiguration
{
  public:
    NedapGoogleConfiguration();

    void validate(NedapAuthenticationMode authenticationMode) const;

    bool operator==(const NedapGoogleConfiguration &other) const;
    bool operator!=(const NedapGoogleConfiguration &other) const;

    // Customer DF name, selected by ISO SELECT to open the virtual card
    ByteVector dfName;

    // Static AES-128 authentication key used when diversification is disabled
    NedapAes128Key authenticationKeyReference{};

    // AES-128 diversification key (AN10922)
    NedapAes128Key diversificationKeyReference{};
    // AES-128 key used to verify and decrypt encrypted (C0) FCI envelopes
    NedapAes128Key fciProtectionKeyReference{};

    // Expected FCI format : plaintext (6F), encrypted (C0) or auto-detected (default)
    NedapFCIProtectionMode fciProtectionMode = NedapFCIProtectionMode::Unknown;

    // DESFire secure-communication mode used for the credential read
    EncryptionMode communicationMode = EncryptionMode::CM_UNKNOWN;
    
    // Timestamp validation
    NedapTimestampPolicy timestampPolicy = NedapTimestampPolicy::RealTimeClock;

    // Timestamp used as the validation reference when ReferenceDate is selected.
    // Independent of the issuance and expiration timestamps contained in the FCI. Unix timestamp in seconds (UTC).
    std::uint64_t referenceTimestamp = 0;

    // Allow MIFARE 2GO SE zero-expiration profile. Disabled by default
    bool allowZeroExpirationTimestamp = false;
};

} // namespace logicalaccess
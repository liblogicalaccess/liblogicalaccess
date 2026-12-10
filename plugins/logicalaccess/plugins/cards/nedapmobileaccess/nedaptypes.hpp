#pragma once

#include <array>
#include <cstdint>

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

namespace logicalaccess
{

// ----------------------------------------
// Cryptographic types
// ----------------------------------------

using NedapAes128Key = std::array<std::uint8_t, NedapConstants::Crypto::AES_128_KEY_SIZE>;

// ----------------------------------------
// Card types
// ----------------------------------------

/**
 * \brief Seven-byte (virtual) card UID.
 */
using NedapCardUID = std::array<std::uint8_t, NedapConstants::Crypto::DESFIRE_VIRTUAL_UID_SIZE>;

// ----------------------------------------
// Apple types
// ----------------------------------------

using NedapAppleTCI = std::array<std::uint8_t, NedapConstants::Apple::ECP_TCI_SIZE>;

// ----------------------------------------
// Google types
// ----------------------------------------

using NedapGoogleTimestamp = std::array<std::uint8_t, NedapConstants::Crypto::GOOGLE_TIMESTAMP_SIZE>;

using NedapGooglePDCap = std::array<std::uint8_t, NedapConstants::FCI::PDCAP1_SIZE>;

// ----------------------------------------
// Wallet platform
// ----------------------------------------

enum class NedapWalletType : std::uint8_t
{
    Unknown = 0x00,
    Apple   = 0x01,
    Google  = 0x02
};

// ----------------------------------------
// Credential usage
// ----------------------------------------

enum class NedapCredentialUsage : std::uint8_t
{
    Express            = 0x00,
    UserAuthentication = 0x01
};

// ----------------------------------------
// Credential application
// ----------------------------------------

/**
 * NEDAP Mobile Access application identifiers.
 *
 * RandomData :
 *   F056C0 - Random data used for Apple key diversification.
 *
 * Credential applications:
 *   F056C1 - CredentialExpress
 *   F056C2 - Credential
 *   F056C3 - ThirdPartyExpress
 *   F056C4 - ThirdParty
 */
enum class NedapCredentialApplication : std::uint8_t
{
    Unknown           = 0x00,
    RandomData        = 0x01,
    CredentialExpress = 0x02,
    Credential        = 0x03,
    ThirdPartyExpress = 0x04,
    ThirdParty        = 0x05
};

// ----------------------------------------
// Credential representation
// ----------------------------------------

enum class NedapCredentialFormat : std::uint8_t
{
    BCD   = 0x00,
    HEX   = 0x01,
    ASCII = 0x02
};

// ----------------------------------------
// Authentication strategy
// ----------------------------------------

enum class NedapAuthenticationMode : std::uint8_t
{
    Diversified = 0x00,
    StaticKey   = 0x01
};

// ----------------------------------------
// User authentication result
// ----------------------------------------

enum class NedapUserAuthenticationStatus : std::uint8_t
{
    NotRequested = 0x00,
    Accepted     = 0x01,
    Pending      = 0x02,
    Rejected     = 0x03,
    Unknown      = 0x04
};

// ----------------------------------------
// FCI protection
// ----------------------------------------

/**
 * \brief Expected Google FCI protection mode.
 *
 * Unknown   : Automatically detect the FCI format.
 * Plain     : Expect plaintext FCI.
 * Encrypted : Expect encrypted FCI.
 */
enum class NedapFCIProtectionMode : std::uint8_t
{
    Unknown   = 0x00,
    Plain     = 0x01,
    Encrypted = 0x02
};

// ----------------------------------------
// Timestamp validation
// ----------------------------------------

enum class NedapTimestampPolicy : std::uint8_t
{
    RealTimeClock = 0x00, // A trusted clock is available
    ReferenceDate = 0x01  // A persisted reference date is used
};

// ----------------------------------------
// Transaction state
// ----------------------------------------

enum class NedapTransactionState : std::uint8_t
{
    Idle                     = 0x00,
    Selecting                = 0x01,
    ApplicationSelected      = 0x02,
    AuthenticationInProgress = 0x03,
    Authenticated            = 0x04,
    Reading                  = 0x05,
    Completed                = 0x06,
    Failed                   = 0x07
};

} // namespace logicalaccess
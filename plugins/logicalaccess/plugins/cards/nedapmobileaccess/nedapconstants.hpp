#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace logicalaccess
{

// ========================================
// NEDAP Mobile Access protocol constants
// ========================================

namespace NedapConstants
{

// ----------------------------------------
// Credential file identifiers
// ----------------------------------------

namespace File
{

constexpr std::size_t FILE_ID_SIZE = 1;

constexpr std::uint8_t ASCII = 0x00;
constexpr std::uint8_t HEX   = 0x01;
constexpr std::uint8_t BCD   = 0x02;

// Random data file
constexpr std::uint8_t RANDOM_DATA = 0x00;

} // namespace File

// ----------------------------------------
// DESFire authentication
// ----------------------------------------

namespace Authentication
{

constexpr std::uint8_t DEFAULT_KEY_NUMBER = 0x00;

} // namespace Authentication

// ----------------------------------------
// ISO7816 / DESFire command definitions
// ----------------------------------------

namespace APDU
{

// DESFire native-command ISO7816 wrapper
constexpr std::uint8_t CLA_DESFIRE = 0x90;

// ISO7816 instructions used by the NEDAP / MIFARE 2GO protocol.
constexpr std::uint8_t INS_AUTHENTICATE        = 0xAA;
constexpr std::uint8_t INS_ADDITIONAL_FRAME    = 0xAF;
constexpr std::uint8_t INS_GET_CARD_UID        = 0x51;
constexpr std::uint8_t INS_SELECT_APPLICATION  = 0x5A;
constexpr std::uint8_t INS_READ_DATA           = 0xBD;
constexpr std::uint8_t INS_USER_AUTHENTICATION = 0xEA;

constexpr std::size_t SHORT_APDU_MAX_DATA_SIZE = 255;
constexpr std::size_t DESFIRE_READ_OFFSET_SIZE = 3;
constexpr std::size_t DESFIRE_READ_LENGTH_SIZE = 3;
constexpr std::size_t DESFIRE_READ_PARAMETERS_SIZE = File::FILE_ID_SIZE + DESFIRE_READ_OFFSET_SIZE + DESFIRE_READ_LENGTH_SIZE;

} // namespace APDU

// ----------------------------------------
// ISO7816 status words
// ----------------------------------------

namespace StatusWord
{

// ISO7816 response
constexpr std::uint16_t SW_ISO7816_SUCCESS = 0x9000;

// DESFire-wrapped responses
constexpr std::uint16_t SW_SUCCESS          = 0x9100;
constexpr std::uint16_t SW_ADDITIONAL_FRAME = 0x91AF;

} // namespace StatusWord

// ----------------------------------------
// Cryptographic parameters
// ----------------------------------------

namespace Crypto
{

constexpr std::size_t AES_BLOCK_SIZE          = 16;
constexpr std::size_t AES_128_KEY_SIZE        = 16;
constexpr std::size_t AES_CMAC_SIZE           = 16;
constexpr std::size_t AES_CMAC_TRUNCATED_SIZE = 8;

constexpr std::size_t RANDOM_DATA_SIZE = AES_BLOCK_SIZE;

constexpr std::size_t DESFIRE_AID_SIZE = 3;

// Virtual card UID : Google VCUID from the FCI, or the Apple UID returned by GetCardUID.
constexpr std::size_t DESFIRE_VIRTUAL_UID_SIZE = 7;

constexpr std::size_t GOOGLE_TIMESTAMP_SIZE = 5;

// NXP AN10922 AES-128 key diversification : CMAC(K, 0x01 || M), with 0x01 || M on one to two blocks.
constexpr std::uint8_t DIVERSIFICATION_CONSTANT      = 0x01;
constexpr std::size_t MAX_DIVERSIFICATION_INPUT_SIZE = 31;

} // namespace Crypto

// ----------------------------------------
// Apple Wallet parameters
// ----------------------------------------

namespace Apple
{

constexpr std::size_t ECP_TCI_SIZE = 3;

} // namespace Apple

// ----------------------------------------
// Google Wallet parameters
// ----------------------------------------

namespace Google
{

// FCI authentication request responses
namespace UserAuthenticationResponse
{

constexpr std::uint8_t ACCEPTED = 0xA5;
constexpr std::uint8_t PENDING  = 0x5A;

} // namespace UserAuthenticationResponse

} // namespace Google

// ----------------------------------------
// Credential parameters
// ----------------------------------------

namespace Credential
{

// NEDAP credential data length, in bytes
constexpr std::size_t CARD_NUMBER_SIZE = 10;

// The maximum number of bytes representable by a 24-bit DESFire value
constexpr std::uint32_t MAX_NATIVE_VALUE = 0xFFFFFF;

} // namespace Credential

// ----------------------------------------
// Google Wallet FCI parameters
// ----------------------------------------

namespace FCI
{

// TLV tags
constexpr std::uint8_t PLAIN_TAG     = 0x6F; // Plain FCI tag
constexpr std::uint8_t PAYLOAD_TAG   = 0x85; // FCI payload tag
constexpr std::uint8_t ENCRYPTED_TAG = 0xC0; // Encrypted FCI tag

// Expected FCI values
constexpr std::uint8_t EXPECTED_INFO           = 0x14;
constexpr std::uint8_t EXPECTED_PDCAP1_1       = 0x02;
constexpr std::uint8_t EXPECTED_PDCAP1_2       = 0x0C;

// Common TLV size
constexpr std::size_t TLV_HEADER_SIZE = 2;

// Plain FCI field sizes
constexpr std::size_t INFO_SIZE               = 1;
constexpr std::size_t PDCAP1_SIZE             = 2;
constexpr std::size_t VERSION_IDENTIFIER_SIZE = 1;

constexpr std::size_t ISSUANCE_TIMESTAMP_SIZE   = Crypto::GOOGLE_TIMESTAMP_SIZE;
constexpr std::size_t EXPIRATION_TIMESTAMP_SIZE = Crypto::GOOGLE_TIMESTAMP_SIZE;

// Plain FCI structure sizes
constexpr std::size_t OUTER_HEADER_SIZE   = TLV_HEADER_SIZE;
constexpr std::size_t PAYLOAD_HEADER_SIZE = TLV_HEADER_SIZE;

constexpr std::size_t PLAIN_PAYLOAD_SIZE = INFO_SIZE + PDCAP1_SIZE + Crypto::DESFIRE_VIRTUAL_UID_SIZE +
                                           VERSION_IDENTIFIER_SIZE + ISSUANCE_TIMESTAMP_SIZE + EXPIRATION_TIMESTAMP_SIZE;

constexpr std::size_t OUTER_PAYLOAD_SIZE = PAYLOAD_HEADER_SIZE + PLAIN_PAYLOAD_SIZE;

constexpr std::size_t PLAIN_FCI_SIZE = OUTER_HEADER_SIZE + OUTER_PAYLOAD_SIZE;

// Encrypted FCI initialization vector size. The MAC is the truncated AES-CMAC (Crypto::AES_CMAC_TRUNCATED_SIZE).
constexpr std::size_t ENCRYPTED_IV_SIZE = 16;

} // namespace FCI

// ----------------------------------------
// DESFire application identifiers (AIDs)
// ----------------------------------------

namespace AID
{

using NedapAID = std::array<std::uint8_t, Crypto::DESFIRE_AID_SIZE>;

// Apple Wallet applications
constexpr NedapAID RANDOM_DATA        = {{0xF0, 0x56, 0xC0}};
constexpr NedapAID CREDENTIAL_EXPRESS = {{0xF0, 0x56, 0xC1}};
constexpr NedapAID CREDENTIAL         = {{0xF0, 0x56, 0xC2}};

// Third-party applications (non diversified authentication)
constexpr NedapAID THIRD_PARTY_EXPRESS = {{0xF0, 0x56, 0xC3}};
constexpr NedapAID THIRD_PARTY         = {{0xF0, 0x56, 0xC4}};

// DESFire master application
constexpr NedapAID MASTER_APPLICATION = {{0x00, 0x00, 0x00}};

} // namespace AID

} // namespace NedapConstants

} // namespace logicalaccess
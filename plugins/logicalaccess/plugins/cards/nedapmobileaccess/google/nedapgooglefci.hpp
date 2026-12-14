#pragma once

#include <cstdint>
#include <vector>

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Parsed Google Wallet FCI information.
 *
 * Represents the plaintext MIFARE 2GO FCI format.
 *
 * The structure contains the decoded FCI information as well as the original timestamp byte representations.
 *
 * Encrypted FCI envelopes are not handled by this structure.
 */
struct NedapGoogleFCI
{
    // ----------------------------------------
    // FCI metadata
    // ----------------------------------------

    std::uint8_t info;              // FCI Info byte. Contains the VCUID length and virtual card type information.
    NedapGooglePDCap pdCap1;        // Platform capability information. Contains PDCap1.1 and PDCap1.2.
    NedapCardUID uid;               // Seven-byte MIFARE 2GO virtual card UID.
    std::uint8_t versionIdentifier; // MIFARE 2GO version identifier.

    // ----------------------------------------
    // Timestamp information
    // ----------------------------------------

    /**
     * \brief Original five-byte issuance timestamp.
     */
    NedapGoogleTimestamp issuanceTimestampBytes;

    /**
     * \brief Original five-byte expiration timestamp.
     */
    NedapGoogleTimestamp expirationTimestampBytes;

    /**
     * \brief Decoded issuance timestamp.
     *
     * Unix timestamp in seconds.
     */
    std::uint64_t issuanceTimestamp;

    /**
     * \brief Decoded expiration timestamp.
     *
     * Unix timestamp in seconds.
     */
    std::uint64_t expirationTimestamp;

    // ----------------------------------------
    // Construction
    // ----------------------------------------

    NedapGoogleFCI()
        : info(0)
        , versionIdentifier(0)
        , issuanceTimestamp(0)
        , expirationTimestamp(0)
    {
        pdCap1.fill(0);
        uid.fill(0);
        issuanceTimestampBytes.fill(0);
        expirationTimestampBytes.fill(0);
    }
};

/**
 * \brief Google Wallet FCI parser.
 *
 * Parses and validates plaintext MIFARE 2GO FCI responses.
 *
 * Encrypted FCI envelopes are not supported.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleFCIParser
{
  public:
    /**
     * \brief Detect whether the FCI data is plaintext or encrypted.
     *
     * The first byte determines the protection mode. Empty data or an unrecognized tag is classified as Unknown.
     *
     * \param data Raw FCI data.
     *
     * \return The detected FCI protection mode.
     */
    static NedapFCIProtectionMode detectFCIFormat(const std::vector<std::uint8_t> &data);

    /**
     * \brief Parse a plaintext Google Wallet FCI.
     *
     * On success, information contains the parsed FCI.
     *
     * On failure, information remains unchanged.
     *
     * \param plaintext Raw plaintext FCI response.
     * \param information Output parsed FCI information.
     *
     * \return true if parsing and validation succeed, false otherwise.
     */
    static bool parse(const std::vector<std::uint8_t> &plaintext, NedapGoogleFCI &information);

  private:
    NedapGoogleFCIParser() = delete;

    /**
     * \brief Validate the supported MIFARE 2GO FCI profile.
     */
    static bool validate(const NedapGoogleFCI &information);
};

} // namespace logicalaccess
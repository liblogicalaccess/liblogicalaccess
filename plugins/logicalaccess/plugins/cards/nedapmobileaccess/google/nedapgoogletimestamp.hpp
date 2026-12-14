#pragma once

#include <cstdint>

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Google Wallet timestamp validation status.
 */
enum class NedapTimestampValidationStatus : std::uint8_t
{
    Valid = 0,

    // The credential has expired.
    Expired,

    // Issuance timestamp is newer than the available reference.
    // Issued after the reference date : only a successful AES authentication can verify the credential.
    AuthenticationRequired,

    // The special zero-expiration SE profile was accepted.
    ZeroExpirationAccepted,

    // Timestamp values are inconsistent or invalid.
    InvalidTimestamp,

    // Configuration is invalid or incompatible.
    InvalidConfiguration
};

/**
 * \brief Result of Google Wallet timestamp validation.
 */
struct LLA_CARDS_NEDAPMOBILEACCESS_API NedapTimestampValidationResult
{
    NedapTimestampValidationStatus status = NedapTimestampValidationStatus::InvalidConfiguration;

    std::uint64_t issuanceTimestamp = 0;
    std::uint64_t expirationTimestamp = 0;
    std::uint64_t referenceTimestamp = 0;

    NedapTimestampValidationResult();

    /**
     * \brief Indicates whether the timestamp validation succeeded.
     */
    bool isValid() const;

    /**
     * \brief Indicates whether the credential must be verified by AES authentication.
     */
    bool requiresAuthentication() const;

    /**
     * \brief Indicates whether the credential has expired.
     */
    bool isExpired() const;
};

/**
 * \brief Google Wallet timestamp decoder and validator.
 *
 * Handles the five byte unsigned big-endian timestamps used by the Google Wallet MIFARE 2GO FCI.
 *
 * No system clock is accessed. The reference timestamp must be supplied by the caller.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleTimestampValidator
{
  public:
    /**
     * \brief Decode a five byte unsigned big-endian timestamp.
     *
     * \param bytes Original five-byte timestamp.
     *
     * \return Decoded Unix timestamp in seconds.
     */
    static std::uint64_t decodeTimestamp(const NedapGoogleTimestamp &bytes) noexcept;

    /**
     * \brief Validate Google Wallet credential timestamps.
     *
     * \param issuanceTimestamp Credential issuance timestamp.
     * \param expirationTimestamp Credential expiration timestamp.
     * \param policy Timestamp validation policy.
     * \param referenceTimestamp Caller provided reference timestamp.
     * \param allowZeroExpirationTimestamp Whether the zero expiration profile exception is explicitly permitted.
     *
     * \return Timestamp validation result.
     */
    static NedapTimestampValidationResult validate(std::uint64_t issuanceTimestamp, std::uint64_t expirationTimestamp,
                                                   NedapTimestampPolicy policy, std::uint64_t referenceTimestamp,
                                                   bool allowZeroExpirationTimestamp);

  private:
    NedapGoogleTimestampValidator() = delete;

};

} // namespace logicalaccess
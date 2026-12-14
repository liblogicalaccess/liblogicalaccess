#pragma once

#include <cstdint>
#include <string>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefci.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgoogletimestamp.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Google Wallet FCI processing status.
 */
enum class NedapGoogleFCIProcessingStatus : std::uint8_t
{
    Success = 0,
    InvalidConfiguration,
    InvalidFci,
    InvalidTimestamp,
    Expired,
    AuthenticationRequired,
    IntegrityCheckFailed,
    DecryptionFailed
};

/**
 * \brief Result of Google Wallet FCI processing.
 */
struct LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleFCIProcessingResult
{
    NedapGoogleFCIProcessingStatus status = NedapGoogleFCIProcessingStatus::InvalidConfiguration;

    std::string message;

    NedapGoogleFCI information;

    NedapTimestampValidationResult timestampResult;

    NedapGoogleFCIProcessingResult();

    /**
     * \brief Indicates whether FCI processing succeeded.
     */
    bool success() const;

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
 * \brief Google Wallet FCI processor.
 *
 * Coordinates :
 * - Google Wallet configuration validation
 * - FCI protection mode resolution
 * - Encrypted FCI integrity verification and decryption
 * - Plaintext FCI parsing
 * - Google FCI profile validation
 * - Timestamp validation
 *
 * With the RealTimeClock policy the system clock is read once per call;
 * with the ReferenceDate policy the configured reference timestamp is used.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleFCIProcessor
{
  public:

    /**
     * \brief Process a Google Wallet FCI.
     *
     * Resolves the timestamp according to the configured timestamp policy, validates the configuration
     * and processes the FCI.
     *
     * \param data Raw Google FCI response.
     * \param configuration Google Wallet configuration.
     *
     * \return FCI processing result.
     */
    static NedapGoogleFCIProcessingResult process(const ByteVector &data, const NedapConfiguration &configuration);

  private:
    NedapGoogleFCIProcessor() = delete;

    /**
     * \brief Process a Google Wallet FCI against an already resolved reference timestamp.
     *
     * \param data Raw Google FCI response.
     * \param configuration Validated Google Wallet configuration.
     * \param referenceTimestamp Resolved Unix timestamp used for timestamp validation.
     *
     * \return FCI processing result.
     */
    static NedapGoogleFCIProcessingResult process(const ByteVector &data, const NedapConfiguration &configuration,
                                                  std::uint64_t referenceTimestamp);

    /**
     * \brief Resolve and verify the FCI protection mode.
     */
    static bool resolveFCIProtectionMode(const ByteVector &data, NedapFCIProtectionMode configuredMode,
                                         NedapFCIProtectionMode &resolvedMode);
};

} // namespace logicalaccess
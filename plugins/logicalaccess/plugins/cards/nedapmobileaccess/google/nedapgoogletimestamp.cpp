#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgoogletimestamp.hpp>

namespace logicalaccess
{

NedapTimestampValidationResult::NedapTimestampValidationResult()
    : status(NedapTimestampValidationStatus::InvalidConfiguration)
    , issuanceTimestamp(0)
    , expirationTimestamp(0)
    , referenceTimestamp(0)
{
}

bool NedapTimestampValidationResult::isValid() const
{
    return status == NedapTimestampValidationStatus::Valid ||
           status == NedapTimestampValidationStatus::ZeroExpirationAccepted;
}

bool NedapTimestampValidationResult::requiresAuthentication() const
{
    return status == NedapTimestampValidationStatus::AuthenticationRequired;
}

bool NedapTimestampValidationResult::isExpired() const
{
    return status == NedapTimestampValidationStatus::Expired;
}

std::uint64_t NedapGoogleTimestampValidator::decodeTimestamp(const NedapGoogleTimestamp &bytes) noexcept
{
    std::uint64_t decoded = 0;

    for (const std::uint8_t byte : bytes)
        decoded = (decoded << 8) | byte;

    return decoded;
}

NedapTimestampValidationResult NedapGoogleTimestampValidator::validate(
    std::uint64_t issuanceTimestamp, std::uint64_t expirationTimestamp,
    NedapTimestampPolicy policy, std::uint64_t referenceTimestamp,
    bool allowZeroExpirationTimestamp)
{
    NedapTimestampValidationResult result;

    result.issuanceTimestamp   = issuanceTimestamp;
    result.expirationTimestamp = expirationTimestamp;
    result.referenceTimestamp  = referenceTimestamp;

    // Validate timestamp policy
    if (policy != NedapTimestampPolicy::RealTimeClock && policy != NedapTimestampPolicy::ReferenceDate)
    {
        result.status = NedapTimestampValidationStatus::InvalidConfiguration;
        return result;
    }

    // A reference timestamp is mandatory for both policies.
    // The caller must provide either the trusted RTC time or the persisted reference date.
    if (referenceTimestamp == 0)
    {
        result.status = NedapTimestampValidationStatus::InvalidConfiguration;
        return result;
    }

    // Explicitly configured zero expiration profile exception.
    // Acceptance here is a timestamp-policy decision.
    if (expirationTimestamp == 0)
    {
        result.status = allowZeroExpirationTimestamp
                            ? NedapTimestampValidationStatus::ZeroExpirationAccepted
                            : NedapTimestampValidationStatus::InvalidTimestamp;

        return result;
    }

    if (issuanceTimestamp == 0 || expirationTimestamp < issuanceTimestamp) // Validate timestamp consistency
    {
        result.status = NedapTimestampValidationStatus::InvalidTimestamp;
        return result;
    }

    // A credential issued after the reader's reference date cannot be validated by its timestamps.
    // The AES authentication must verify it instead.
    if (issuanceTimestamp > referenceTimestamp)
    {
        result.status = NedapTimestampValidationStatus::AuthenticationRequired;
        return result;
    }

    // The credential has expired
    if (expirationTimestamp < referenceTimestamp)
    {
        result.status = NedapTimestampValidationStatus::Expired;
        return result;
    }

    result.status = NedapTimestampValidationStatus::Valid;
    return result;
}

} // namespace logicalaccess
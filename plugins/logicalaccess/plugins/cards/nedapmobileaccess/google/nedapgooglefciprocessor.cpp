#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefciprocessor.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefcidecryptor.hpp>

#include <ctime>
#include <exception>
#include <string>
#include <utility>

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

namespace logicalaccess
{

namespace
{

/**
 * \brief Create a failed FCI processing result.
 */
NedapGoogleFCIProcessingResult failure(NedapGoogleFCIProcessingStatus status, const std::string &message)
{
    NedapGoogleFCIProcessingResult result;

    result.status  = status;
    result.message = message;

    return result;
}

/**
 * \brief Map a decryption failure onto the corresponding processing status.
 */
NedapGoogleFCIProcessingStatus toProcessingStatus(NedapFCIDecryptionStatus status)
{
    switch (status)
    {
    case NedapFCIDecryptionStatus::IntegrityCheckFailed: return NedapGoogleFCIProcessingStatus::IntegrityCheckFailed;

    case NedapFCIDecryptionStatus::DecryptionFailed:
    case NedapFCIDecryptionStatus::InvalidPadding: return NedapGoogleFCIProcessingStatus::DecryptionFailed;

    default: return NedapGoogleFCIProcessingStatus::InvalidFci;
    }
}

} // namespace

NedapGoogleFCIProcessingResult::NedapGoogleFCIProcessingResult()
    : status(NedapGoogleFCIProcessingStatus::InvalidConfiguration)
{
}

bool NedapGoogleFCIProcessingResult::success() const
{
    return status == NedapGoogleFCIProcessingStatus::Success;
}

bool NedapGoogleFCIProcessingResult::requiresAuthentication() const
{
    return status == NedapGoogleFCIProcessingStatus::AuthenticationRequired;
}

bool NedapGoogleFCIProcessingResult::isExpired() const
{
    return status == NedapGoogleFCIProcessingStatus::Expired;
}

NedapGoogleFCIProcessingResult NedapGoogleFCIProcessor::process(const ByteVector &data,
                                                                const NedapConfiguration &configuration)
{
    try
    {
        configuration.validate();
    }
    catch (const std::exception &e)
    {
        return failure(NedapGoogleFCIProcessingStatus::InvalidConfiguration, e.what());
    }

    if (configuration.google.timestampPolicy == NedapTimestampPolicy::ReferenceDate)
        return process(data, configuration, configuration.google.referenceTimestamp);

    const std::time_t now = std::time(nullptr);

    if (now <= 0)
        return failure(NedapGoogleFCIProcessingStatus::InvalidConfiguration,
                       "Unable to obtain the current system timestamp.");

    return process(data, configuration, static_cast<std::uint64_t>(now));
}

NedapGoogleFCIProcessingResult NedapGoogleFCIProcessor::process(const ByteVector &data,
                                                                const NedapConfiguration &configuration,
                                                                std::uint64_t referenceTimestamp)
{
    if (configuration.walletType != NedapWalletType::Google)
        return failure(NedapGoogleFCIProcessingStatus::InvalidConfiguration,
                       "Google FCI processing requires Google Wallet configuration.");

    if (data.empty())
        return failure(NedapGoogleFCIProcessingStatus::InvalidFci, "Google FCI is empty.");

    NedapFCIProtectionMode resolvedMode;

    if (!resolveFCIProtectionMode(data, configuration.google.fciProtectionMode, resolvedMode))
        return failure(NedapGoogleFCIProcessingStatus::InvalidFci,
                       "Google FCI protection mode does not match the received FCI.");

    ByteVector plaintext;

    if (resolvedMode == NedapFCIProtectionMode::Encrypted)
    {
        NedapFCIDecryptionResult decryptionResult =
            NedapGoogleFCIDecryptor::decrypt(data, configuration.google.fciProtectionKeyReference);

        if (!decryptionResult.success())
            return failure(toProcessingStatus(decryptionResult.status), decryptionResult.message);

        plaintext = std::move(decryptionResult.plaintext);
    }
    else
    {
        plaintext = data;
    }

    NedapGoogleFCI information;

    if (!NedapGoogleFCIParser::parse(plaintext, information))
        return failure(NedapGoogleFCIProcessingStatus::InvalidFci, "Google FCI parsing or profile validation failed.");

    NedapGoogleFCIProcessingResult result;
    result.information     = information;
    result.timestampResult = NedapGoogleTimestampValidator::validate(
        information.issuanceTimestamp, information.expirationTimestamp, configuration.google.timestampPolicy,
        referenceTimestamp, configuration.google.allowZeroExpirationTimestamp);

    switch (result.timestampResult.status)
    {
    case NedapTimestampValidationStatus::Valid:
        result.status  = NedapGoogleFCIProcessingStatus::Success;
        result.message = "Google FCI processed successfully.";
        break;

    case NedapTimestampValidationStatus::ZeroExpirationAccepted:
        result.status  = NedapGoogleFCIProcessingStatus::Success;
        result.message = "Google FCI timestamp profile accepted; authenticity has not been established.";
        break;

    case NedapTimestampValidationStatus::AuthenticationRequired:
        result.status  = NedapGoogleFCIProcessingStatus::AuthenticationRequired;
        result.message = "Google credential issued after the reference date : AES authentication must verify it.";
        break;

    case NedapTimestampValidationStatus::Expired:
        result.status  = NedapGoogleFCIProcessingStatus::Expired;
        result.message = "Google credential has expired.";
        break;

    case NedapTimestampValidationStatus::InvalidTimestamp:
        result.status  = NedapGoogleFCIProcessingStatus::InvalidTimestamp;
        result.message = "Google FCI timestamps are invalid.";
        break;

    case NedapTimestampValidationStatus::InvalidConfiguration:
    default:
        result.status  = NedapGoogleFCIProcessingStatus::InvalidConfiguration;
        result.message = "Google timestamp configuration is invalid.";
        break;
    }

    return result;
}

bool NedapGoogleFCIProcessor::resolveFCIProtectionMode(const ByteVector &data, NedapFCIProtectionMode configuredMode,
                                                       NedapFCIProtectionMode &resolvedMode)
{
    if (data.empty())
        return false;

    const NedapFCIProtectionMode detectedMode = NedapGoogleFCIParser::detectFCIFormat(data);

    if (detectedMode == NedapFCIProtectionMode::Unknown)
        return false;

    switch (configuredMode)
    {
    case NedapFCIProtectionMode::Unknown: resolvedMode = detectedMode; return true;

    case NedapFCIProtectionMode::Plain:
    case NedapFCIProtectionMode::Encrypted:
        if (configuredMode != detectedMode)
            return false;

        resolvedMode = detectedMode;
        return true;

    default: return false;
    }
}

} // namespace logicalaccess
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgoogleconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaputils.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{

NedapGoogleConfiguration::NedapGoogleConfiguration()
    : authenticationKeyReference{}
    , diversificationKeyReference{}
    , fciProtectionKeyReference{}
    , fciProtectionMode(NedapFCIProtectionMode::Unknown)
    , communicationMode(EncryptionMode::CM_UNKNOWN)
    , timestampPolicy(NedapTimestampPolicy::RealTimeClock)
    , referenceTimestamp(0)
    , allowZeroExpirationTimestamp(false)
{
}

void NedapGoogleConfiguration::validate(NedapAuthenticationMode authenticationMode) const
{
    EXCEPTION_ASSERT_WITH_LOG(!dfName.empty() && dfName.size() <= NedapConstants::APDU::SHORT_APDU_MAX_DATA_SIZE,
        LibLogicalAccessException, "NEDAP Google configuration : DF name must contain between 1 and 255 bytes.");

    switch (authenticationMode)
    {
    case NedapAuthenticationMode::Diversified:
        NedapUtils::validateKeyNotEmpty(diversificationKeyReference,
            "NEDAP Google configuration : diversification key is missing.");
        break;

    case NedapAuthenticationMode::StaticKey:
        NedapUtils::validateKeyNotEmpty(authenticationKeyReference,
            "NEDAP Google configuration : static authentication key is missing.");
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "NEDAP Google configuration : invalid authentication mode.");
    }

    switch (fciProtectionMode)
    {
    case NedapFCIProtectionMode::Unknown:
    case NedapFCIProtectionMode::Plain:
        break;

    case NedapFCIProtectionMode::Encrypted:
        NedapUtils::validateKeyNotEmpty(fciProtectionKeyReference,
            "NEDAP Google configuration : FCI protection key is missing.");
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "NEDAP Google configuration : invalid FCI protection mode.");
    }

    NedapUtils::validateCommunicationMode(communicationMode,
        "NEDAP Google configuration : invalid credential communication mode.");

    switch (timestampPolicy)
    {
    case NedapTimestampPolicy::RealTimeClock:
        break;

    case NedapTimestampPolicy::ReferenceDate:
        EXCEPTION_ASSERT_WITH_LOG(referenceTimestamp != 0,
            LibLogicalAccessException, "NEDAP Google configuration : reference timestamp is not initialized.");
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "NEDAP Google configuration : invalid timestamp policy.");
    }
}

bool NedapGoogleConfiguration::operator==(const NedapGoogleConfiguration &other) const
{
    return dfName == other.dfName &&
           authenticationKeyReference == other.authenticationKeyReference &&
           diversificationKeyReference == other.diversificationKeyReference &&
           fciProtectionKeyReference == other.fciProtectionKeyReference &&
           fciProtectionMode == other.fciProtectionMode &&
           communicationMode == other.communicationMode &&
           timestampPolicy == other.timestampPolicy &&
           referenceTimestamp == other.referenceTimestamp &&
           allowZeroExpirationTimestamp == other.allowZeroExpirationTimestamp;
}

bool NedapGoogleConfiguration::operator!=(const NedapGoogleConfiguration &other) const
{
    return !(*this == other);
}

} // namespace logicalaccess
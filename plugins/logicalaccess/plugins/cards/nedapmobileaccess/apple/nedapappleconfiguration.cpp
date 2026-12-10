#include <logicalaccess/plugins/cards/nedapmobileaccess/apple/nedapappleconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaputils.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <cstdint>

namespace logicalaccess
{

NedapAppleConfiguration::NedapAppleConfiguration()
    : terminalCapabilitiesIdentifier{}
    , randomKeyReference{}
    , diversificationKeyReference{}
    , authenticationKeyReference{}
    , communicationMode(EncryptionMode::CM_UNKNOWN)
{
}

void NedapAppleConfiguration::validate(NedapAuthenticationMode authenticationMode) const
{
    // Zero TCI is treated as unconfigured
    EXCEPTION_ASSERT_WITH_LOG(std::any_of(terminalCapabilitiesIdentifier.begin(), terminalCapabilitiesIdentifier.end(),
                                          [](std::uint8_t byte) { return byte != 0x00; }),
        LibLogicalAccessException, "NEDAP Apple configuration : TCI is not configured.");

    NedapUtils::validateCommunicationMode(communicationMode,
        "NEDAP Apple configuration : invalid credential communication mode.");

    switch (authenticationMode)
    {
    case NedapAuthenticationMode::Diversified:
        // The random-data application is only read to diversify the credential key.
        NedapUtils::validateKeyNotEmpty(randomKeyReference,
            "NEDAP Apple configuration : random application authentication key is missing.");
        NedapUtils::validateKeyNotEmpty(diversificationKeyReference,
            "NEDAP Apple configuration : diversification key is missing.");
        break;

    case NedapAuthenticationMode::StaticKey:
        NedapUtils::validateKeyNotEmpty(authenticationKeyReference,
            "NEDAP Apple configuration : static authentication key is missing.");
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "NEDAP Apple configuration : invalid authentication mode.");
    }
}

bool NedapAppleConfiguration::operator==(const NedapAppleConfiguration &other) const
{
    return terminalCapabilitiesIdentifier == other.terminalCapabilitiesIdentifier &&
           randomKeyReference == other.randomKeyReference &&
           diversificationKeyReference == other.diversificationKeyReference &&
           authenticationKeyReference == other.authenticationKeyReference &&
           communicationMode == other.communicationMode;
}

bool NedapAppleConfiguration::operator!=(const NedapAppleConfiguration &other) const
{
    return !(*this == other);
}

} // namespace logicalaccess
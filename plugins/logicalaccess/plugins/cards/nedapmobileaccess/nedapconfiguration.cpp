#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconfiguration.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <iterator>
#include <string>

namespace logicalaccess
{

namespace
{

struct CredentialApplicationRule
{
    NedapCredentialApplication application;
    NedapCredentialUsage usage;
    NedapAuthenticationMode authenticationMode;
    const char *name;
};

constexpr CredentialApplicationRule credentialApplicationRules[] = {
    {NedapCredentialApplication::CredentialExpress, NedapCredentialUsage::Express, NedapAuthenticationMode::Diversified,
      "CredentialExpress"},
    {NedapCredentialApplication::Credential, NedapCredentialUsage::UserAuthentication, NedapAuthenticationMode::Diversified,
      "Credential"},
    {NedapCredentialApplication::ThirdPartyExpress, NedapCredentialUsage::Express, NedapAuthenticationMode::StaticKey,
      "ThirdPartyExpress"},
    {NedapCredentialApplication::ThirdParty, NedapCredentialUsage::UserAuthentication, NedapAuthenticationMode::StaticKey,
      "ThirdParty"}};

} // namespace

NedapConfiguration::NedapConfiguration()
    : walletType(NedapWalletType::Unknown)
    , usage(NedapCredentialUsage::Express)
    , application(NedapCredentialApplication::CredentialExpress)
    , outputFormat(NedapCredentialFormat::BCD)
    , authenticationMode(NedapAuthenticationMode::Diversified)
{
}

void NedapConfiguration::validate() const
{
    EXCEPTION_ASSERT_WITH_LOG(walletType == NedapWalletType::Apple || walletType == NedapWalletType::Google,
        LibLogicalAccessException, "NEDAP configuration : wallet type is not configured or unsupported.");

    EXCEPTION_ASSERT_WITH_LOG(outputFormat == NedapCredentialFormat::BCD || outputFormat == NedapCredentialFormat::HEX ||
                                  outputFormat == NedapCredentialFormat::ASCII,
        LibLogicalAccessException, "NEDAP configuration : invalid credential format.");

    // Each credential application imposes its own usage and authentication mode
    // which also rejects out-of-range values for both fields
    const auto rule = std::find_if(std::begin(credentialApplicationRules), std::end(credentialApplicationRules),
        [this](const CredentialApplicationRule &r) { return r.application == application; });

    EXCEPTION_ASSERT_WITH_LOG(rule != std::end(credentialApplicationRules),
        LibLogicalAccessException, "NEDAP configuration : invalid credential application.");

    EXCEPTION_ASSERT_WITH_LOG(usage == rule->usage, LibLogicalAccessException,
        std::string("NEDAP ") + rule->name + " application has an incompatible credential usage.");

    EXCEPTION_ASSERT_WITH_LOG(authenticationMode == rule->authenticationMode, LibLogicalAccessException,
        std::string("NEDAP ") + rule->name + " application has an incompatible authentication mode.");

    if (walletType == NedapWalletType::Apple)
        apple.validate(authenticationMode);
    else
        google.validate(authenticationMode);
}

bool NedapConfiguration::operator==(const NedapConfiguration &other) const
{
    return authenticationMode == other.authenticationMode && walletType == other.walletType &&
           usage == other.usage && application == other.application && outputFormat == other.outputFormat &&
           apple == other.apple && google == other.google;
}

bool NedapConfiguration::operator!=(const NedapConfiguration &other) const
{
    return !(*this == other);
}

} // namespace logicalaccess
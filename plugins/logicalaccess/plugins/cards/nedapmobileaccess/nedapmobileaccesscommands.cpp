#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesscommands.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaputils.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesschip.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <utility>

namespace logicalaccess
{

namespace
{

bool isValidCredentialApplication(NedapCredentialApplication application)
{
    return application == NedapCredentialApplication::CredentialExpress ||
           application == NedapCredentialApplication::Credential ||
           application == NedapCredentialApplication::ThirdPartyExpress ||
           application == NedapCredentialApplication::ThirdParty;
}

} // namespace

// ----------------------------------------
// Constructor
// ----------------------------------------

NedapMobileAccessCommands::NedapMobileAccessCommands()
    : NedapMobileAccessCommands(CMD_NEDAP_MOBILE_ACCESS)
{
}

NedapMobileAccessCommands::NedapMobileAccessCommands(std::string cmdtype)
    : Commands(std::move(cmdtype))
    , authenticated_(false)
    , transactionActive_(false)
    , hasLastFCI_(false)
    , transactionState_(NedapTransactionState::Idle)
{
}

NedapMobileAccessCommands::~NedapMobileAccessCommands()
{
    // Wipe session key material.
    clearAuthenticationState();
}

// ----------------------------------------
// Chip access
// ----------------------------------------

std::shared_ptr<NedapMobileAccessChip> NedapMobileAccessCommands::getNedapMobileAccessChip() const
{
    return std::dynamic_pointer_cast<NedapMobileAccessChip>(getChip());
}

// ----------------------------------------
// Configuration
// ----------------------------------------

void NedapMobileAccessCommands::setConfiguration(const NedapConfiguration &configuration)
{
    validateConfiguration(configuration);

    configuration_ = configuration;
    resetSessionState();
}

const NedapConfiguration &NedapMobileAccessCommands::getConfiguration() const
{
    return configuration_;
}

void NedapMobileAccessCommands::resetConfiguration()
{
    configuration_ = NedapConfiguration();
    resetSessionState();
}

void NedapMobileAccessCommands::resetSessionState()
{
    clearAuthenticationState();
    clearLastFCI();

    transactionActive_ = false;
    transactionState_  = NedapTransactionState::Idle;
}

// ----------------------------------------
// Configuration validation
// ----------------------------------------

void NedapMobileAccessCommands::validateConfiguration() const
{
    validateConfiguration(configuration_);
}

void NedapMobileAccessCommands::validateConfiguration(const NedapConfiguration &configuration) const
{
    configuration.validate();
}

// ----------------------------------------
// Application identifiers
// ----------------------------------------

ByteVector NedapMobileAccessCommands::getApplicationId(NedapCredentialApplication application) const
{
    switch (application)
    {
    case NedapCredentialApplication::RandomData:
        return NedapUtils::toByteVector(NedapConstants::AID::RANDOM_DATA);

    case NedapCredentialApplication::CredentialExpress:
        return NedapUtils::toByteVector(NedapConstants::AID::CREDENTIAL_EXPRESS);

    case NedapCredentialApplication::Credential:
        return NedapUtils::toByteVector(NedapConstants::AID::CREDENTIAL);

    case NedapCredentialApplication::ThirdPartyExpress:
        return NedapUtils::toByteVector(NedapConstants::AID::THIRD_PARTY_EXPRESS);

    case NedapCredentialApplication::ThirdParty:
        return NedapUtils::toByteVector(NedapConstants::AID::THIRD_PARTY);

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unsupported NEDAP Mobile Access application.");
    }
}

ByteVector NedapMobileAccessCommands::getRandomApplicationId() const
{
    return getApplicationId(NedapCredentialApplication::RandomData);
}

ByteVector NedapMobileAccessCommands::getCredentialApplicationId() const
{
    EXCEPTION_ASSERT_WITH_LOG(isValidCredentialApplication(configuration_.application), LibLogicalAccessException,
                              "Invalid NEDAP credential application.");

    return getApplicationId(configuration_.application);
}

// ----------------------------------------
// File identifiers
// ----------------------------------------

std::uint8_t NedapMobileAccessCommands::getRandomDataFileNumber() const
{
    return NedapConstants::File::RANDOM_DATA;
}

std::size_t NedapMobileAccessCommands::getRandomDataLength() const
{
    return NedapConstants::Crypto::RANDOM_DATA_SIZE;
}

std::uint8_t NedapMobileAccessCommands::getFileNumber(NedapCredentialFormat format) const
{
    switch (format)
    {
    case NedapCredentialFormat::ASCII:
        return NedapConstants::File::ASCII;

    case NedapCredentialFormat::HEX:
        return NedapConstants::File::HEX;

    case NedapCredentialFormat::BCD:
        return NedapConstants::File::BCD;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unsupported NEDAP credential format.");
    }
}

// ----------------------------------------
// Authentication state
// ----------------------------------------

bool NedapMobileAccessCommands::isAuthenticated() const
{
    return authenticated_;
}

void NedapMobileAccessCommands::setAuthenticated(bool authenticated)
{
    authenticated_ = authenticated;

    if (authenticated)
    {
        transactionState_ = NedapTransactionState::Authenticated;
    }
    else
    {
        clearAuthenticationState();
    }
}

void NedapMobileAccessCommands::setSessionKeys(const ByteVector &sessionKey, const ByteVector &sessionIV)
{
    security::secureZeroBuffer(sessionKey_);
    sessionKey_ = sessionKey;

    setSessionIV(sessionIV);
}

void NedapMobileAccessCommands::setSessionIV(const ByteVector &sessionIV)
{
    security::secureZeroBuffer(sessionIV_);
    sessionIV_ = sessionIV;
}

const ByteVector &NedapMobileAccessCommands::getSessionKey() const
{
    return sessionKey_;
}

const ByteVector &NedapMobileAccessCommands::getSessionIV() const
{
    return sessionIV_;
}

void NedapMobileAccessCommands::clearAuthenticationState()
{
    authenticated_ = false;

    security::secureZeroBuffer(sessionKey_);
    security::secureZeroBuffer(sessionIV_);
    sessionKey_.clear();
    sessionIV_.clear();
}

// ----------------------------------------
// Transaction state
// ----------------------------------------

bool NedapMobileAccessCommands::isTransactionActive() const
{
    return transactionActive_;
}

void NedapMobileAccessCommands::setTransactionActive(bool active)
{
    transactionActive_ = active;

    if (!active)
    {
        clearAuthenticationState();
        transactionState_ = NedapTransactionState::Idle;
    }
}

NedapTransactionState NedapMobileAccessCommands::getTransactionState() const
{
    return transactionState_;
}

void NedapMobileAccessCommands::setTransactionState(NedapTransactionState state)
{
    transactionState_ = state;

    if (state == NedapTransactionState::Idle || state == NedapTransactionState::Failed)
        clearAuthenticationState();
}

// ----------------------------------------
// Google FCI state
// ----------------------------------------

bool NedapMobileAccessCommands::hasLastFCI() const
{
    return hasLastFCI_;
}

const NedapGoogleFCI *NedapMobileAccessCommands::getLastFCI() const
{
    return hasLastFCI_ ? &lastFCI_ : nullptr;
}

void NedapMobileAccessCommands::setLastFCI(const NedapGoogleFCI &fci)
{
    lastFCI_    = fci;
    hasLastFCI_ = true;
}

void NedapMobileAccessCommands::clearLastFCI()
{
    lastFCI_    = NedapGoogleFCI();
    hasLastFCI_ = false;
}

} // namespace logicalaccess
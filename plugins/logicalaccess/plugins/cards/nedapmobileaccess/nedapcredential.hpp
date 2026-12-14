#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

namespace logicalaccess
{

/**
 * \brief Represents a retrieved NEDAP Mobile Access credential.
 *
 * The card number is retained in its original byte representation.
 *
 * Conversion to a printable representation should be performed by a dedicated credential-formatting component.
 */
struct NedapCredential
{
    // ----------------------------------------
    // Credential identification
    // ----------------------------------------

    /**
     * \brief Wallet platform from which the credential was retrieved.
     */
    NedapWalletType walletType;

    /**
     * \brief NEDAP credential application.
     */
    NedapCredentialApplication application;

    /**
     * \brief DESFire application identifier associated with the credential.
     *
     * For Apple this identifies the selected NEDAP application.
     * For Google this identifies the credential application selected after the DF name.
     */
    NedapConstants::AID::NedapAID applicationId;

    /**
     * \brief Virtual card UID. Empty when unavailable.
     */
    ByteVector uid;
    /**
     * \brief Indicates whether the card UID is available.
     */
    bool hasUID;

    // ----------------------------------------
    // Credential data
    // ----------------------------------------

    /**
     * \brief Original credential number bytes.
     *
     * NEDAP Mobile Access credential numbers contain exactly 10 bytes.
     */
    ByteVector cardNumber;

    /**
     * \brief Representation of the retrieved credential number.
     */
    NedapCredentialFormat format;

    // ----------------------------------------
    // Credential metadata
    // ----------------------------------------

    /**
     * \brief Credential usage selected during the reading process.
     */
    NedapCredentialUsage usage;

    /**
     * \brief Result of the device user-authentication procedure.
     */
    NedapUserAuthenticationStatus authenticationStatus;

    // ----------------------------------------
    // Construction
    // ----------------------------------------

    NedapCredential()
        : walletType(NedapWalletType::Unknown)
        , application(NedapCredentialApplication::Unknown)
        , hasUID(false)
        , format(NedapCredentialFormat::BCD)
        , usage(NedapCredentialUsage::Express)
        , authenticationStatus(NedapUserAuthenticationStatus::NotRequested)
    {
        applicationId.fill(0);
    }

    /**
     * \brief Checks the structural validity of the credential.
     *
     * A credential whose user authentication is pending carries no card number.
     *
     * This method does not perform credential encoding validation or cryptographic verification.
     */
    bool isValid() const
    {
        if (walletType != NedapWalletType::Apple && walletType != NedapWalletType::Google)
            return false;

        if (application == NedapCredentialApplication::Unknown)
            return false;

        const bool pending = authenticationStatus == NedapUserAuthenticationStatus::Pending;

        if (pending ? !cardNumber.empty() : cardNumber.size() != NedapConstants::Credential::CARD_NUMBER_SIZE)
            return false;

        if (hasUID && uid.size() != NedapConstants::Crypto::DESFIRE_VIRTUAL_UID_SIZE)
            return false;

        if (!hasUID && !uid.empty())
            return false;

        switch (format)
        {
        case NedapCredentialFormat::BCD:
        case NedapCredentialFormat::HEX:
        case NedapCredentialFormat::ASCII: break;

        default: return false;
        }

        return true;
    }
};

} // namespace logicalaccess
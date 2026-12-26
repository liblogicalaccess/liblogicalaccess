/**
 * \file alirotypes.hpp
 * \brief Data of an Aliro transaction.
 */

#ifndef LOGICALACCESS_ALIROTYPES_HPP
#define LOGICALACCESS_ALIROTYPES_HPP

#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/aliro/lla_cards_aliro_api.hpp>

#include <memory>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * \brief Who the reader is, for the phones. Public keys have 65 bytes: 04, x and y.
 */
struct LLA_CARDS_ALIRO_API AliroReaderIdentity
{
    /**
     * \brief The identifier (16 bytes) shared by the readers of an installation. A phone
     * uses it to find its credential.
     */
    ByteVector groupIdentifier;

    /**
     * \brief The identifier (16 bytes) of this reader in its group: a random value, chosen
     * once.
     */
    ByteVector groupSubIdentifier;

    /**
     * \brief The private key of the reader. Its storage signs, so it can stay in a
     * PKCS#11 token or in a TPM.
     */
    std::shared_ptr<P256Key> privateKey;

    /**
     * \brief The X.509 certificate of the reader (DER), or empty: the phones then know the
     * public key of the reader.
     */
    ByteVector certificate;

    /**
     * \brief The public key that issued the certificate. Required with a certificate.
     */
    ByteVector issuerPublicKey;

    /**
     * \brief The public key that the phones know for the group. Empty for the usual one: the
     * issuer of the certificate if there is one, or the key of the reader.
     */
    ByteVector groupPublicKey;
};

/**
 * \brief A credential that is already known by the reader.
 */
struct LLA_CARDS_ALIRO_API AliroKnownCredential
{
    ByteVector publicKey; /**< 65 bytes */

    /**
     * \brief The secret key of a previous transaction, for the fast ones. It may be empty.
     */
    ByteVector persistentKey;
};

/**
 * \brief When the phone asks its user to authenticate.
 */
enum class AliroUserAuthentication : unsigned char
{
    DEVICE_SETTING        = 0x01, /**< As set on the phone */
    DEVICE_SETTING_SECURE = 0x02, /**< The same, for an action that only locks */
    FORCED                = 0x03  /**< Always */
};

struct LLA_CARDS_ALIRO_API AliroAuthenticationOptions
{
    AliroUserAuthentication userAuthentication = AliroUserAuthentication::DEVICE_SETTING;

    /**
     * \brief The credentials for the fast transactions, and to find a public key from its
     * short identifier.
     */
    std::vector<AliroKnownCredential> knownCredentials;

    /**
     * \brief Try the fast transaction if a known credential has a persistent key. It doesn't
     * allow to request the documents.
     */
    bool allowFast = true;

    /**
     * \brief Ask the short identifier of the public key instead of the key. The key must be
     * one of the known ones.
     */
    bool useKeySlot = false;
};

/**
 * \brief The application of the phone, given by its selection.
 */
struct LLA_CARDS_ALIRO_API AliroApplication
{
    std::vector<unsigned short> versions; /**< Of the protocol, such as 0x0100 */
    ByteVector proprietaryInformation;    /**< Used by the keys of the session */
    ByteVector vendorId;                  /**< Of the phone (3 bytes), or empty */
    ByteVector productId;                 /**< Or empty */
    ByteVector firmwareVersion;           /**< Or empty */
};

/**
 * \brief What the credential offers. Bits of AliroCredential::signaling.
 */
enum AliroSignaling : unsigned short
{
    ALIRO_HAS_ACCESS_DOCUMENT     = 0x0001,
    ALIRO_HAS_REVOCATION_DOCUMENT = 0x0002,
    ALIRO_STEP_UP_NEEDS_SELECTION = 0x0004,
    ALIRO_MAILBOX_NOT_EMPTY       = 0x0008,
    ALIRO_MAILBOX_READABLE        = 0x0010,
    ALIRO_MAILBOX_WRITABLE        = 0x0020
};

/**
 * \brief The credential of the phone.
 */
struct LLA_CARDS_ALIRO_API AliroCredential
{
    /**
     * \brief Its public key (65 bytes). The phone proved that it has the private key. This
     * doesn't tell that it may open: the caller must know this key, or verify a document that
     * contains it.
     */
    ByteVector publicKey;

    /**
     * \brief The secret key to keep, with the public one, for the next fast transactions.
     */
    ByteVector persistentKey;

    bool fast = false;                    /**< Authenticated by a persistent key */
    unsigned short signaling = 0;         /**< See AliroSignaling */
    std::string accessDocumentDate;       /**< When it was signed, or empty */
    std::string revocationDocumentDate;   /**< When it was signed, or empty */
    ByteVector mailboxSubset;             /**< Part of the mailbox, or empty */
};

/**
 * \brief The end of a transaction, told to the phone.
 */
enum class AliroReaderStatus : unsigned short
{
    PUBLIC_KEY_NOT_FOUND    = 0x0001,
    PUBLIC_KEY_EXPIRED      = 0x0002,
    PUBLIC_KEY_NOT_TRUSTED  = 0x0003,
    INVALID_SIGNATURE       = 0x0004,
    INVALID_DATA_FORMAT     = 0x0006,
    INVALID_DATA_CONTENT    = 0x0007,
    STATUS_WORD_ERROR       = 0x0020,
    NO_KEY_SLOT             = 0x0021,
    NO_PUBLIC_KEY           = 0x0022,
    NO_SIGNATURE            = 0x0023,
    INVALID_ACCESS_RIGHTS   = 0x0025,
    HARDWARE_ISSUE          = 0x0026,
    SECURE                  = 0x0100, /**< Locked */
    UNSECURE                = 0x0101, /**< Unlocked */
    OBSTRUCTED              = 0x0102,
    SECURING                = 0x0180, /**< Being locked */
    UNSECURING              = 0x0181, /**< Being unlocked */
    UNKNOWN                 = 0x0182
};
}

#endif /* LOGICALACCESS_ALIROTYPES_HPP */

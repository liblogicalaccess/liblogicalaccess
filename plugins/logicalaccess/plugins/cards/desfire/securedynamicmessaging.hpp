/**
 * \file securedynamicmessaging.hpp
 * \brief Secure Dynamic Messaging (SDM), also named SUN, of DESFire EV3, DUOX and NTAG DNA.
 */

#ifndef LOGICALACCESS_SECUREDYNAMICMESSAGING_HPP
#define LOGICALACCESS_SECUREDYNAMICMESSAGING_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>

namespace logicalaccess
{
/**
 * \brief What the card inserts in a file when it is read without authentication.
 *
 * All the offsets are in bytes from the start of the file.
 */
struct LLA_CARDS_DESFIRE_API SDMConfiguration
{
    bool mirrorUID         = false; /**< Insert the UID. */
    bool mirrorReadCounter = false; /**< Insert the read counter. */
    bool limitReadCounter  = false; /**< Refuse to be read more than readCounterLimit times. */
    bool encryptFileData   = false; /**< Encrypt a part of the file. */
    bool mirrorGPIOStatus  = false; /**< Insert the state of the pins (NTAG X DNA, DUOX). */
    bool asciiEncoding     = true;  /**< Insert hexadecimal characters. */

    /**
     * \brief The key that encrypts the UID and the counter. AR_FREE to insert them in clear,
     * AR_NEVER to not insert them.
     */
    TaskAccessRights metaReadKey = AR_NEVER;
    /** \brief The key of the MAC and of the encrypted file data. AR_NEVER for none. */
    TaskAccessRights fileReadKey = AR_NEVER;
    /** \brief The key required to read the counter. AR_FREE for none. */
    TaskAccessRights counterReadKey = AR_NEVER;
    /**
     * \brief The number of the private key that signs, in place of the MAC (NTAG X DNA only).
     * AR_NEVER for a MAC. The other cards require AR_NEVER.
     */
    TaskAccessRights signatureKey = AR_NEVER;

    unsigned int uidOffset         = 0; /**< The UID, in clear. */
    unsigned int readCounterOffset = 0; /**< The counter, in clear. */
    unsigned int piccDataOffset    = 0; /**< The encrypted UID and counter. */
    unsigned int gpioStatusOffset  = 0; /**< The state of the pins. */
    unsigned int macInputOffset    = 0; /**< The start of the data that is authenticated. */
    unsigned int encOffset         = 0; /**< The start of the encrypted file data. */
    unsigned int encLength         = 0; /**< The length of the encrypted file data. */
    unsigned int macOffset         = 0; /**< The MAC or the signature. */
    unsigned int readCounterLimit  = 0; /**< The maximum number of reads. */

    /**
     * \brief Encode the settings as ChangeFileSettings expects them, from SDMOptions.
     */
    ByteVector encode() const;
};

/**
 * \brief The names of the URL parameters that the card fills. An empty one is not used.
 */
struct LLA_CARDS_DESFIRE_API SDMUriParameters
{
    std::string uid;               /**< The UID, in clear. */
    std::string piccData = "picc"; /**< The encrypted UID and counter. */
    std::string readCounter;       /**< The counter, in clear. */
    std::string mac = "mac";       /**< The MAC, or the signature. */
    /**
     * \brief The number of the private key that signs, in place of the MAC (NTAG X DNA only).
     * AR_NEVER for a MAC.
     */
    TaskAccessRights signatureKey = AR_NEVER;
};

/**
 * \brief A URL with placeholders, and the matching settings.
 */
struct LLA_CARDS_DESFIRE_API SDMUri
{
    std::string uri;
    SDMConfiguration configuration;
};

/**
 * \brief The UID and the counter that the card inserted.
 */
struct LLA_CARDS_DESFIRE_API SDMPICCData
{
    ByteVector uid;                /**< Empty if the card doesn't insert it. */
    bool hasReadCounter = false;   /**< Whether the card inserts the counter. */
    std::uint32_t readCounter = 0; /**< The number of times that the file was read. */
};

/**
 * \brief Prepares the URL of a tag, and verifies the ones that it produces.
 *
 * The verification doesn't need the card. It only proves that the URL comes from the card: the
 * caller must also refuse a counter that is not greater than the last one of the same UID, or
 * an old URL can be used again.
 *
 * Only the AES mode is supported, not the LRP one.
 */
class LLA_CARDS_DESFIRE_API SecureDynamicMessaging
{
  public:
    /** \brief Where the URL starts in an NDEF file: length, record header and prefix code. */
    static constexpr unsigned int NDEF_URI_OFFSET = 7;

    /**
     * \brief Add the parameters that the card fills to a URL.
     *
     * The settings use the key 2 for the encryption, the key 1 for the MAC, and authenticate
     * everything from the start of the URL to the MAC. The counter can be read freely.
     * \param baseUri The URL.
     * \param parameters The names of the parameters.
     */
    static SDMUri createUri(const std::string &baseUri, const SDMUriParameters &parameters);

    /**
     * \brief Decrypt the UID and the counter.
     * \param metaReadKey The AES-128 key SDMMetaRead.
     * \param encrypted The 16 encrypted bytes.
     * \throw LibLogicalAccessException if the result is not valid, such as with a wrong key.
     */
    static SDMPICCData decryptPICCData(std::shared_ptr<Key> metaReadKey,
                                       const ByteVector &encrypted);

    /**
     * \brief Compute the MAC that the card inserts.
     * \param fileReadKey The AES-128 key SDMFileRead.
     * \param piccData The UID and the counter that the card inserts, in clear or not.
     * \param input The data of the file from macInputOffset to macOffset, as it was read.
     * \return 8 bytes.
     */
    static ByteVector computeMAC(std::shared_ptr<Key> fileReadKey, const SDMPICCData &piccData,
                                 const ByteVector &input);

    /**
     * \brief Decrypt the part of the file that the card encrypts.
     * \param fileReadKey The AES-128 key SDMFileRead.
     * \param piccData The UID and the counter that the card inserts.
     * \param encrypted The encrypted data, a multiple of 16 bytes.
     */
    static ByteVector decryptFileData(std::shared_ptr<Key> fileReadKey,
                                      const SDMPICCData &piccData, const ByteVector &encrypted);

    /**
     * \brief Verify a URL whose settings come from createUri().
     * \param uri The URL, as it was read.
     * \param parameters The names of the parameters, the same as for createUri().
     * \param metaReadKey The key 2. Not used if the UID and the counter are in clear.
     * \param fileReadKey The key 1.
     * \param piccData Set to the UID and the counter if the MAC is right.
     * \return Whether the MAC is right. False too if a parameter is missing or malformed.
     */
    static bool verifyUri(const std::string &uri, const SDMUriParameters &parameters,
                          std::shared_ptr<Key> metaReadKey, std::shared_ptr<Key> fileReadKey,
                          SDMPICCData &piccData);

    /**
     * \brief Verify a URL that a NTAG X DNA signed, whose settings come from createUri().
     * \param uri The URL, as it was read.
     * \param parameters The names of the parameters, the same as for createUri().
     * \param metaReadKey The key 2. Not used if the UID and the counter are in clear.
     * \param curve The curve of the key.
     * \param publicKey The public key of the card: 04h, x then y. It is not a secret.
     * \param piccData Set to the UID and the counter if the signature is right.
     * \return Whether the signature is right. False too if a parameter is missing or malformed.
     */
    static bool verifySignedUri(const std::string &uri, const SDMUriParameters &parameters,
                                std::shared_ptr<Key> metaReadKey, CurveID curve,
                                const ByteVector &publicKey, SDMPICCData &piccData);
};
}

#endif /* LOGICALACCESS_SECUREDYNAMICMESSAGING_HPP */

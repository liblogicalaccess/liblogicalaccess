/**
 * \file alirocrypto.hpp
 * \brief Keys, signatures and secure channel of Aliro.
 */

#ifndef LOGICALACCESS_ALIROCRYPTO_HPP
#define LOGICALACCESS_ALIROCRYPTO_HPP

#include <logicalaccess/plugins/cards/aliro/alirotypes.hpp>

#include <cstdint>

namespace logicalaccess
{
namespace aliro
{
/// A public key: 04, x and y.
constexpr size_t PUBLIC_KEY_SIZE = 65;
constexpr size_t KEY_SIZE        = 32;

struct KeyPair
{
    ByteVector privateKey;
    ByteVector publicKey;
};

LLA_CARDS_ALIRO_API KeyPair generateKeyPair();

/// Get the public key of a private one.
LLA_CARDS_ALIRO_API ByteVector getPublicKey(const ByteVector &privateKey);

/// Get the x coordinate of a public key. Throws if the key isn't on the curve.
LLA_CARDS_ALIRO_API ByteVector getX(const ByteVector &publicKey);

/// ECDSA with P-256 and SHA-256. The signature has 64 bytes.
LLA_CARDS_ALIRO_API ByteVector sign(const ByteVector &privateKey, const ByteVector &data);
LLA_CARDS_ALIRO_API bool verify(const ByteVector &publicKey, const ByteVector &data,
                                const ByteVector &signature);

/// The short identifier of a public key.
LLA_CARDS_ALIRO_API ByteVector getKeySlot(const ByteVector &publicKey);

/// HKDF with SHA-256 (RFC 5869).
LLA_CARDS_ALIRO_API ByteVector hkdf(const ByteVector &key, const ByteVector &salt,
                                    const ByteVector &info, size_t length);

/// AES-256-GCM without additional data: the encrypted data, then the tag of 16 bytes.
LLA_CARDS_ALIRO_API ByteVector encryptGCM(const ByteVector &key, const ByteVector &iv,
                                          const ByteVector &data);
/// Returns false if the data are not authentic.
LLA_CARDS_ALIRO_API bool decryptGCM(const ByteVector &key, const ByteVector &iv,
                                    const ByteVector &data, ByteVector &plain);

/**
 * \brief A secure channel. Each side has its key and its counter.
 */
class LLA_CARDS_ALIRO_API SecureChannel
{
  public:
    SecureChannel(ByteVector readerKey, ByteVector deviceKey);
    ~SecureChannel();
    SecureChannel(const SecureChannel &) = delete;
    SecureChannel &operator=(const SecureChannel &) = delete;

    /// The data sent by the reader.
    ByteVector encryptCommand(const ByteVector &data);
    /// The data sent by the phone. Throws if they are not authentic.
    ByteVector decryptResponse(const ByteVector &data);

    /// The other side, to simulate a phone.
    ByteVector decryptCommand(const ByteVector &data);
    ByteVector encryptResponse(const ByteVector &data);

  private:
    ByteVector readerKey_;
    ByteVector deviceKey_;
    uint32_t readerCounter_ = 1;
    uint32_t deviceCounter_ = 1;
};

/**
 * \brief What both sides know after the first command, from which the keys are derived.
 */
struct LLA_CARDS_ALIRO_API Transaction
{
    ByteVector groupPublicKey;
    ByteVector readerIdentifier; /**< Group, then reader: 32 bytes */
    ByteVector readerEphemeralKey;
    ByteVector deviceEphemeralKey;
    ByteVector identifier;             /**< 16 random bytes */
    ByteVector flags;                  /**< Parameters and user authentication */
    ByteVector proprietaryInformation; /**< Of the selection */
    ByteVector commandExtension;       /**< Of the vendor of the reader, or empty */
    ByteVector responseExtension;      /**< Of the vendor of the phone, or empty */

    /// What the reader, or the phone, signs.
    ByteVector getReaderSignedData() const;
    ByteVector getDeviceSignedData() const;

    /// The secret of a standard transaction, from the ephemeral keys.
    ByteVector deriveSharedKey(const ByteVector &ephemeralPrivateKey,
                               const ByteVector &otherPublicKey) const;

    /// Keys of a standard transaction: reader, device, step-up.
    ByteVector deriveStandardKeys(const ByteVector &sharedKey) const;
    /// The key for the next fast transactions.
    ByteVector derivePersistentKey(const ByteVector &sharedKey,
                                   const ByteVector &credentialPublicKey) const;
    /// Keys of a fast transaction: cryptogram, reader, device.
    ByteVector deriveFastKeys(const ByteVector &persistentKey,
                              const ByteVector &credentialPublicKey) const;

  private:
    ByteVector getSignedData(const ByteVector &usage) const;
    ByteVector getSalt(const std::string &label, const ByteVector &credentialPublicKey) const;
    ByteVector getInfo() const;
};

/// The key number \a index of derived ones.
LLA_CARDS_ALIRO_API ByteVector getDerivedKey(const ByteVector &keys, size_t index);

/// The keys of the step-up phase, for the documents.
LLA_CARDS_ALIRO_API ByteVector deriveStepUpKey(const ByteVector &stepUpKey, bool reader);
}
}

#endif /* LOGICALACCESS_ALIROCRYPTO_HPP */

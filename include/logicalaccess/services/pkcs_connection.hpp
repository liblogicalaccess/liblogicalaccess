#pragma once

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

#include <map>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * A slot of a PKCS#11 library, and the token that it contains.
 */
struct PKCSSlot
{
    size_t id = 0;
    std::string description;
    std::string manufacturer;

    /**
     * What follows is only set if there is a token that the library recognizes.
     */
    bool hasToken = false;
    std::string tokenLabel;
    std::string tokenManufacturer;
    std::string tokenModel;
    std::string tokenSerialNumber;

    /**
     * The CKF_* flags of the token, for instance to know if its password is locked.
     */
    unsigned long tokenFlags = 0;
};

/**
 * Attributes of a PKCS#11 object: the raw values, by type (CKA_*).
 *
 * The numbers (CK_ULONG) have the size and the byte order of an unsigned long of the computer.
 */
using PKCSAttributes = std::map<unsigned long, ByteVector>;

/**
 * Connection to a PKCS#11 token, implemented by the PKCS plugin. It is created with
 * LibraryManager::getPKCSConnection(), and closed when it is destroyed.
 *
 * It can be used by several threads.
 */
class LLA_CORE_API PKCSConnection
{
  public:
    virtual ~PKCSConnection() = default;

    /**
     * Log in to the token. Otherwise, this is done by the first operation.
     *
     * If the token rejects the password, the same error is reported from then on without
     * trying again, as tokens get locked after a few attempts.
     */
    virtual void open() = 0;

    virtual bool isOpen() const = 0;

    /**
     * AES-CBC operations with a key of the token, without padding.
     * @param keyId The CKA_ID attribute of the key.
     */
    virtual ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                  const ByteVector &keyId) = 0;
    virtual ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                  const ByteVector &keyId) = 0;

    /**
     * 3DES-CBC operations with a key of the token, without padding. The token must already
     * have the key.
     * @param keyId The CKA_ID attribute of the key.
     */
    virtual ByteVector tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                        const ByteVector &keyId) = 0;
    virtual ByteVector tripleDESDecrypt(const ByteVector &data, const ByteVector &iv,
                                        const ByteVector &keyId) = 0;

    /**
     * Sign with a P-256 private key of the token (CKM_ECDSA). The token must
     * already have the key.
     * @param digest The SHA-256 of the data to sign.
     * @param keyId The CKA_ID attribute of the key.
     * @return r and s, with the same length.
     */
    virtual ByteVector ecdsaSign(const ByteVector &digest, const ByteVector &keyId) = 0;

    /**
     * Get the public key of a P-256 private key. It must be in the token too, with
     * the same CKA_ID, or be an attribute of the private key.
     * @return 04, x and y.
     */
    virtual ByteVector getECPublicKey(const ByteVector &keyId) = 0;

    /**
     * Create an AES key in the token, permanently. It can encrypt and decrypt, but its value
     * can never be read from the token.
     * @param keyId The CKA_ID attribute of the key. No other object may already have it.
     * @param length 16, 24 or 32 bytes.
     */
    virtual void generateAesKey(const ByteVector &keyId, size_t length,
                                const std::string &label) = 0;

    /**
     * Same as generateAesKey(), with a known value.
     */
    virtual void importAesKey(const ByteVector &keyId, const ByteVector &value,
                              const std::string &label) = 0;

    /**
     * Delete a secret key from the token. This can't be undone.
     *
     * Nothing is deleted if there is no such key, or if several ones have this CKA_ID.
     */
    virtual void deleteKey(const ByteVector &keyId) = 0;

    /**
     * Find the objects of the token that have all the given attributes, or all of them if
     * there is none.
     * @param types The attributes to get. The ones that an object doesn't have, or that the
     * token doesn't reveal, are missing from the result.
     */
    virtual std::vector<PKCSAttributes> findObjects(const PKCSAttributes &attributes,
                                                    const std::vector<unsigned long> &types) = 0;

    /**
     * List the slots of the PKCS#11 library. This doesn't log in, so the slot and the password
     * of the connection don't matter.
     */
    virtual std::vector<PKCSSlot> getSlots() = 0;

    /**
     * End the login, which PKCS#11 shares between everything in the process that uses the
     * token. The next operation logs in again.
     *
     * This is only needed for the tokens that keep it once all the connections are closed.
     */
    virtual void logout() = 0;
};
}

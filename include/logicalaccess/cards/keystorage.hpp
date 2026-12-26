/**
 * \file keystorage.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Key storage description.
 */

#ifndef LOGICALACCESS_KEYSTORAGE_HPP
#define LOGICALACCESS_KEYSTORAGE_HPP

#include <logicalaccess/readerproviders/readerprovider.hpp>

namespace logicalaccess
{
/**
 * \brief The key storage types.
 */
typedef enum {
    KST_COMPUTER_MEMORY = 0x00, /**< Key stored in computer memory */
    KST_READER_MEMORY   = 0x01, /**< Key stored in reader memory */
    KST_SAM             = 0x02, /**< Key stored in SAM */
    KST_PKCS            = 0x04, /**< Key store in PKCS#11 */
    KST_TPM             = 0x05, /**< Key stored in a TPM 2.0 */
    KST_CALYPSO_SAM     = 0x06  /**< Key stored in a Calypso SAM */
} KeyStorageType;

/**
 * \brief A Key storage base class. The key storage specify where the key is stored in
 * memory. It can have cryptographic functionalities.
 */
class LLA_CORE_API KeyStorage : public XmlSerializable,
                                        public std::enable_shared_from_this<KeyStorage>
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    virtual ~KeyStorage() = default;

    /**
     * \brief Get the key storage type.
     * \return The key storage type.
     */
    virtual KeyStorageType getType() const = 0;

    /**
     * \brief Whether this storage must be bound to a KeyStorageContext before it is used.
     * See bindKeyStorage().
     */
    virtual bool needsContext() const { return false; }

    /**
     * \brief The name of the KeyStorageContext this storage refers to.
     */
    virtual std::string getContextName() const { return ""; }

    /**
     * Encrypt or decrypt AES-CBC data using this storage's key.
     * Unsupported operations throw LibLogicalAccessException.
     * The IV must be an AES block; callers may use AESCryptoService to normalize
     * an empty IV. Implementations providing these operations must also report
     * support through supportsAES().
     */
    virtual bool supportsAES() const { return false; }
    virtual ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                  std::shared_ptr<Key> key);
    virtual ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                  std::shared_ptr<Key> key);

    /**
     * Calculate an AES-CMAC. The default uses the storage's AES-CBC encryption;
     * storages can override this to use a native MAC operation.
     */
    virtual ByteVector aesCmac(const ByteVector &data, std::shared_ptr<Key> key);

    /**
     * Encrypt or decrypt 3DES-CBC data using this storage's key.
     * Unsupported operations throw LibLogicalAccessException.
     * The IV must be a DES block. Implementations providing these operations must also
     * report support through supportsTripleDES().
     */
    virtual bool supportsTripleDES() const { return false; }
    virtual ByteVector tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                        std::shared_ptr<Key> key);
    virtual ByteVector tripleDESDecrypt(const ByteVector &data, const ByteVector &iv,
                                        std::shared_ptr<Key> key);

    /**
     * Sign with this storage's P-256 private key. ECDSACryptoService is easier to use.
     * Unsupported operations throw LibLogicalAccessException. Implementations providing
     * these operations must also report support through supportsECDSA().
     * \param digest The SHA-256 of the data to sign.
     * \return 64 bytes: r and s.
     */
    virtual bool supportsECDSA() const { return false; }
    virtual ByteVector ecdsaSign(const ByteVector &digest, std::shared_ptr<Key> key);

    /**
     * Get the public key of this storage's P-256 private key.
     * \return 65 bytes: 04, x and y.
     */
    virtual ByteVector getECPublicKey(std::shared_ptr<Key> key);

    /**
     * Diversify an independent key copy in place using its configured method.
     * The copy must retain its configured key length and reference the resulting key's storage.
     * A zero key length denotes an unspecified length.
     * The default uses a storage-aware diversification method and
     * places the resulting bytes in computer memory. A storage may override this
     * to manage a non-exportable derived key instead.
     * Implementations must not alter the original key or shared storage state.
     * Unsupported diversification throws LibLogicalAccessException.
     */
    virtual void diversifyKey(std::shared_ptr<Key> key, const ByteVector &diversification);

    /**
     * Export the key bytes for operations that require plaintext key material.
     * The caller is responsible for handling the returned sensitive bytes.
     * Non-exportable storage must throw LibLogicalAccessException.
     */
    virtual ByteVector exportKeyData(std::shared_ptr<Key> key);

    /**
     * \brief Get the key storage instance from a key storage type.
     * \return The key storage instance.
     */
    static std::shared_ptr<KeyStorage> getKeyStorageFromType(KeyStorageType kst);

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    /**
      * Retrieve an entry from the metadata key/value store
      */
    std::string getMetadata(const std::string &key);

    /**
     * Check whether or not a metadata named "key"
     * is available
     */
    bool hasMetadata(const std::string &key) const;

    /**
     * Add a new metadata to the KeyStorage
     */
    void addMetadata(const std::string &key, const std::string &value);

  protected:
    /**
     * \brief Replace the value of a key by its diversified one.
     * \param key The key to change. It must use this storage.
     * \param diversification The diversification input. Nothing is done if it is empty.
     * \param replaceStorage Move the key to the computer memory. This needs a diversification
     * method that uses the key storage.
     * \throw LibLogicalAccessException if the key has no diversification method, or if the
     * result does not have the length of the key.
     */
    void diversifyKeyToMemory(std::shared_ptr<Key> key, const ByteVector &diversification,
                              bool replaceStorage);
    std::map<std::string, std::string> metadata_;
};
}

#endif /* LOGICALACCESS_KEYSTORAGE_HPP */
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
    KST_COMPUTER_MEMORY = 0x00, /* Key stored in computer memory */
    KST_READER_MEMORY   = 0x01, /* Key stored in reader memory */
    KST_SAM             = 0x02, /* Key stored in SAM */
    KST_PKCS            = 0x04  /* Key store in PKCS#11 */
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
    std::map<std::string, std::string> metadata_;
};
}

#endif /* LOGICALACCESS_KEYSTORAGE_HPP */
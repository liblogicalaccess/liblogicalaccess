/**
 * \file tpmkeystoragecontext.hpp
 * \brief Connection to the TPM of the computer.
 */

#ifndef LOGICALACCESS_TPMKEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_TPMKEYSTORAGECONTEXT_HPP

#include <logicalaccess/cards/keystoragecontext.hpp>

namespace logicalaccess
{
class TPMConnection;

/**
 * \brief Connection to the TPM of the computer, used by TPMKeyStorage.
 *
 * It avoids to connect and to search for the key at each operation, and gives the same
 * authorization to several keys.
 */
class LLA_CORE_API TPMKeyStorageContext : public KeyStorageContext
{
  public:
    explicit TPMKeyStorageContext(std::string name = "");
    ~TPMKeyStorageContext() override;

    KeyStorageType getType() const override
    {
        return KST_TPM;
    }

    std::string getDefaultXmlNodeName() const override
    {
        return "TPMKeyStorageContext";
    }

    void open() override;
    void close() override;
    bool isOpen() const override;
    std::shared_ptr<KeyStorage> bind(const std::shared_ptr<Key> &key) override;

    /**
     * \brief Set the authorization of the keys that do not have their own, set with
     * TPMKeyStorage::setAuthorization(). It is never serialized.
     *
     * It must be set before the context is used by several threads.
     */
    void setAuthorization(const ByteVector &authorization);

    /**
     * \brief AES-CBC operation, for internal usage by TPMKeyStorage.
     * \param authorization The one of the key, or empty to use the one of the context.
     */
    ByteVector aesCrypt(uint32_t handle, const ByteVector &objectName,
                        const ByteVector &authorization, size_t keyLength,
                        const ByteVector &data, const ByteVector &iv, bool encrypt);

    /**
     * \brief P-256 operations, for internal usage by TPMKeyStorage.
     * \param authorization The one of the key, or empty to use the one of the context.
     */
    ByteVector ecdsaSign(uint32_t handle, const ByteVector &objectName,
                         const ByteVector &authorization, const ByteVector &digest);
    ByteVector getECPublicKey(uint32_t handle, const ByteVector &objectName);

  protected:
    void serializeSettings(boost::property_tree::ptree &node) override;
    void unSerializeSettings(boost::property_tree::ptree &node) override;

  private:
    std::unique_ptr<TPMConnection> connection_;
    ByteVector authorization_;
};
}

#endif /* LOGICALACCESS_TPMKEYSTORAGECONTEXT_HPP */

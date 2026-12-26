#pragma once

#include <logicalaccess/cards/keystorage.hpp>
#include <cstdint>

namespace logicalaccess
{
class TPMKeyStorageContext;

/**
 * Reference to a pre-provisioned persistent TPM 2.0 key: AES, or P-256 to sign.
 * Configure a persistent handle, an expected object Name, or both. A Name alone
 * searches persistent objects and requires a unique match; a handle and Name
 * together verify that handle.
 * The authorization is supplied at runtime and is never serialized.
 *
 * The storage can be used alone: it then connects to the TPM at each operation. It can also
 * refer to a TPMKeyStorageContext, which keeps the connection. See setContextName().
 */
class LLA_CORE_API TPMKeyStorage : public KeyStorage
{
  public:
    TPMKeyStorage() = default;

    /**
     * Bind a storage to a context. See bindKeyStorage().
     */
    TPMKeyStorage(const TPMKeyStorage &storage, std::shared_ptr<TPMKeyStorageContext> context);

    ~TPMKeyStorage() override;
    TPMKeyStorage(const TPMKeyStorage &) = delete;
    TPMKeyStorage &operator=(const TPMKeyStorage &) = delete;

    KeyStorageType getType() const override { return KST_TPM; }
    bool supportsAES() const override;
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    bool supportsECDSA() const override;
    ByteVector ecdsaSign(const ByteVector &digest, std::shared_ptr<Key> key) override;
    ByteVector getECPublicKey(std::shared_ptr<Key> key) override;

    std::string getDefaultXmlNodeName() const override { return "TPMKeyStorage"; }
    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;

    uint32_t getHandle() const { return handle_; }
    void setHandle(uint32_t handle) { handle_ = handle; }
    const ByteVector &getObjectName() const { return objectName_; }
    void setObjectName(const ByteVector &name) { objectName_ = name; }

    /**
     * Set the authorization of the key. It is optional with a context that has one.
     */
    void setAuthorization(const ByteVector &authorization);

    bool needsContext() const override { return usesContext_ && !context_; }
    std::string getContextName() const override { return contextName_; }

    /**
     * Use a TPMKeyStorageContext. Its name can be empty.
     */
    void setContextName(const std::string &name)
    {
        usesContext_ = true;
        contextName_ = name;
        context_.reset();
    }

  private:
    ByteVector aesCrypt(const ByteVector &data, const ByteVector &iv,
                        const std::shared_ptr<Key> &key, bool encrypt);
    void checkUsable(const std::shared_ptr<Key> &key) const;

    uint32_t handle_ = 0;
    ByteVector objectName_;
    ByteVector authorization_;
    bool usesContext_ = false;
    std::string contextName_;

    // Not serialized.
    std::shared_ptr<TPMKeyStorageContext> context_;
};
}

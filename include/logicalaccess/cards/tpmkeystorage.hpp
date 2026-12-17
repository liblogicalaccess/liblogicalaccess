#pragma once

#include <logicalaccess/cards/keystorage.hpp>
#include <cstdint>

namespace logicalaccess
{
/**
 * Reference to a pre-provisioned persistent TPM 2.0 AES key.
 * Configure a persistent handle, an expected object Name, or both. A Name alone
 * searches persistent objects and requires a unique match; a handle and Name
 * together verify that handle.
 * The authorization is supplied at runtime and is never serialized.
 */
class LLA_CORE_API TPMKeyStorage : public KeyStorage
{
  public:
    TPMKeyStorage() = default;
    ~TPMKeyStorage() override;
    TPMKeyStorage(const TPMKeyStorage &) = delete;
    TPMKeyStorage &operator=(const TPMKeyStorage &) = delete;

    KeyStorageType getType() const override { return KST_TPM; }
    bool supportsAES() const override;
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;

    std::string getDefaultXmlNodeName() const override { return "TPMKeyStorage"; }
    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;

    uint32_t getHandle() const { return handle_; }
    void setHandle(uint32_t handle) { handle_ = handle; }
    const ByteVector &getObjectName() const { return objectName_; }
    void setObjectName(const ByteVector &name) { objectName_ = name; }
    void setAuthorization(const ByteVector &authorization);

  private:
    ByteVector aesCrypt(const ByteVector &data, const ByteVector &iv,
                        const std::shared_ptr<Key> &key, bool encrypt);

    uint32_t handle_ = 0;
    ByteVector objectName_;
    ByteVector authorization_;
};
}

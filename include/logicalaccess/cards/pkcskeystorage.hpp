#pragma once

#include <logicalaccess/cards/keystorage.hpp>

namespace logicalaccess
{
class PKCSKeyStorageContext;

/**
 * A storage to represent a key stored in a PKCS#11 token.
 *
 * It only identifies the key. The token is described by a PKCSKeyStorageContext, which the
 * storage refers to by name. The storage must be bound to this context before it can be
 * used: card commands do it with the contexts of the reader configuration, and
 * bindKeyStorage() can be used otherwise.
 */
class LLA_CORE_API PKCSKeyStorage : public KeyStorage
{
  public:
    PKCSKeyStorage() = default;

    /**
     * Bind a storage to a context. See bindKeyStorage().
     */
    PKCSKeyStorage(const PKCSKeyStorage &storage, std::shared_ptr<PKCSKeyStorageContext> context);

    KeyStorageType getType() const override
    {
        return KST_PKCS;
    }

    bool supportsAES() const override { return true; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    bool supportsTripleDES() const override { return true; }
    ByteVector tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                std::shared_ptr<Key> key) override;
    ByteVector tripleDESDecrypt(const ByteVector &data, const ByteVector &iv,
                                std::shared_ptr<Key> key) override;
    bool supportsECDSA() const override { return true; }
    ByteVector ecdsaSign(const ByteVector &digest, std::shared_ptr<Key> key) override;
    ByteVector getECPublicKey(std::shared_ptr<Key> key) override;

    bool needsContext() const override { return context_ == nullptr; }
    std::string getContextName() const override { return context_name_; }

    /**
     * The name of the PKCSKeyStorageContext to use. It can be empty, as the one of a context.
     */
    void set_context_name(const std::string &name)
    {
        context_name_ = name;
        context_.reset();
    }

    std::string getDefaultXmlNodeName() const override
    {
        return "PKCSStorage";
    }

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    const ByteVector &get_key_id() const
    {
        return pkcs_object_id_;
    }

    void set_key_id(const ByteVector &keyid)
    {
        pkcs_object_id_ = keyid;
    }

  private:
    PKCSKeyStorageContext &boundContext() const;

    /**
     * The CKA_ID attribute value that represent
     * the ID of the key on the PKCS token.
     */
    ByteVector pkcs_object_id_;

    std::string context_name_;

    // Not serialized.
    std::shared_ptr<PKCSKeyStorageContext> context_;
};
}

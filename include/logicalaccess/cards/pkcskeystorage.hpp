#pragma once

#include <logicalaccess/cards/keystorage.hpp>
#include <unordered_map>

namespace logicalaccess
{
/**
 * A storage to represent a key store in a PKCS token.
 */
class LLA_CORE_API PKCSKeyStorage : public KeyStorage
{
  public:
    KeyStorageType getType() const override
    {
        return KST_PKCS;
    }

    bool supportsAES() const override { return true; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;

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

    size_t get_slot_id() const
    {
        return slot_id_;
    }

    void set_slot_id(size_t slot_id)
    {
        slot_id_ = slot_id;
    }

    const std::string &get_pkcs_session_password() const
    {
        return pkcs_session_password_;
    }

    void set_pkcs_session_password(const std::string &pwd)
    {
        pkcs_session_password_ = pwd;
    }

    const std::unordered_map<std::string, std::string> &get_pkcs_properties() const
    {
        return pkcs_properties_;
    }

    void set_pkcs_properties(const std::unordered_map<std::string, std::string> &d)
    {
        pkcs_properties_ = d;
    }

    const std::string &get_pkcs_shared_object_path() const
    {
        return pkcs_library_shared_object_path_;
    }

    void set_pkcs_shared_object_path(const std::string &d)
    {
        pkcs_library_shared_object_path_ = d;
    }

  private:
    /**
     * The CKA_ID attribute value that represent
     * the ID of the key on the PKCS token.
     */
    ByteVector pkcs_object_id_;

    // Password to log into the PKCS session.
    // This might be serialized in cleartext, which is bad.
    // Changing that will need LLA refactoring.
    std::string pkcs_session_password_;

    /*
     * PKCS Token slot id.
     */
    size_t slot_id_ = 0;

    // The following value should not lives in the KeyStorage object.
    // But until we can refactor the cryptographic API of LLA, this will
    // have to do.

    // cppkcs will ignore the value of env_PROTECCIO_CONF_DIR_ and
    // pkcs_library_shared_object_path_ if the underlying was already
    // loaded. env_PROTECCIO_CONF_DIR_ is also ignored if the environment
    // variable is already set.

    // The value that we will set to the PROTECCIO_CONF_DIR
    // environment variable (and others). This is needed by the
    // atosnethsm PKCS library implementation.
    std::unordered_map<std::string, std::string> pkcs_properties_;

    // Path to the PKCS shared object that the cppkcs library will use.
    std::string pkcs_library_shared_object_path_;
};
}

#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/cards/tpmkeystoragecontext.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <boost/property_tree/ptree.hpp>

#include "tpmconnection.hpp"

namespace logicalaccess
{
TPMKeyStorage::TPMKeyStorage(const TPMKeyStorage &storage, std::shared_ptr<TPMKeyStorageContext> context)
    : handle_(storage.handle_)
    , objectName_(storage.objectName_)
    , authorization_(storage.authorization_)
    , usesContext_(true)
    , contextName_(storage.contextName_)
    , context_(std::move(context))
{
}

TPMKeyStorage::~TPMKeyStorage()
{
    security::secureZeroBuffer(authorization_);
}

void TPMKeyStorage::setAuthorization(const ByteVector &authorization)
{
    ByteVector copy = authorization;
    security::secureZeroBuffer(authorization_);
    authorization_ = std::move(copy);
}

bool TPMKeyStorage::supportsAES() const
{
#ifdef LLA_BUILD_TPM
    return true;
#else
    return false;
#endif
}

ByteVector TPMKeyStorage::aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                     std::shared_ptr<Key> key)
{
    return aesCrypt(data, iv, key, true);
}

ByteVector TPMKeyStorage::aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                     std::shared_ptr<Key> key)
{
    return aesCrypt(data, iv, key, false);
}

ByteVector TPMKeyStorage::aesCrypt(const ByteVector &data, const ByteVector &iv,
                                   const std::shared_ptr<Key> &key, bool encrypt)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage().get() == this,
                              LibLogicalAccessException, "The key does not use this TPM key storage.");
    if (context_)
        return context_->aesCrypt(handle_, objectName_, authorization_, key->getLength(), data, iv, encrypt);

    EXCEPTION_ASSERT_WITH_LOG(!usesContext_, LibLogicalAccessException,
                              "The TPM key storage must be bound to its context '" + contextName_ +
                                  "' before it can be used.");
    return TPMConnection().aesCrypt({handle_, objectName_}, authorization_, key->getLength(), data, iv, encrypt);
}

void TPMKeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    if (handle_ != 0)
        node.put("Handle", handle_);
    if (!objectName_.empty())
        node.put("ObjectName", BufferHelper::getHex(objectName_));
    if (usesContext_)
        node.put("ContextName", contextName_);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void TPMKeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    const auto handle = node.get_child_optional("Handle");
    const auto name = node.get_child_optional("ObjectName");
    handle_ = handle ? handle->get_value<uint32_t>() : 0;
    objectName_ = name ? BufferHelper::fromHexString(name->get_value<std::string>()) : ByteVector();
    security::secureZeroBuffer(authorization_);
    authorization_.clear();

    const auto contextName = node.get_child_optional("ContextName");
    usesContext_ = contextName.is_initialized();
    contextName_ = contextName ? contextName->get_value<std::string>() : std::string();
    context_.reset();
}
}

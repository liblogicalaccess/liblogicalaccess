#include <logicalaccess/cards/pkcskeystorage.hpp>
#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/pkcskeystoragecontext.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/pkcs_connection.hpp>

namespace logicalaccess
{
PKCSKeyStorage::PKCSKeyStorage(const PKCSKeyStorage &storage,
                               std::shared_ptr<PKCSKeyStorageContext> context)
    : PKCSKeyStorage(storage)
{
    context_ = std::move(context);
}

PKCSKeyStorageContext &PKCSKeyStorage::boundContext() const
{
    EXCEPTION_ASSERT_WITH_LOG(context_, LibLogicalAccessException,
                              "The PKCS#11 key storage must be bound to its context '" +
                                  context_name_ + "' before it can be used.");
    return *context_;
}

ByteVector PKCSKeyStorage::aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                      std::shared_ptr<Key>)
{
    return boundContext().getConnection()->aesEncrypt(data, iv, pkcs_object_id_);
}

ByteVector PKCSKeyStorage::aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                      std::shared_ptr<Key>)
{
    return boundContext().getConnection()->aesDecrypt(data, iv, pkcs_object_id_);
}

ByteVector PKCSKeyStorage::tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                            std::shared_ptr<Key>)
{
    return boundContext().getConnection()->tripleDESEncrypt(data, iv, pkcs_object_id_);
}

ByteVector PKCSKeyStorage::tripleDESDecrypt(const ByteVector &data, const ByteVector &iv,
                                            std::shared_ptr<Key>)
{
    return boundContext().getConnection()->tripleDESDecrypt(data, iv, pkcs_object_id_);
}

ByteVector PKCSKeyStorage::ecdsaSign(const ByteVector &digest, std::shared_ptr<Key>)
{
    return boundContext().getConnection()->ecdsaSign(digest, pkcs_object_id_);
}

ByteVector PKCSKeyStorage::getECPublicKey(std::shared_ptr<Key>)
{
    return boundContext().getConnection()->getECPublicKey(pkcs_object_id_);
}

void PKCSKeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("KeyIdentity", BufferHelper::getHex(pkcs_object_id_));
    node.put("ContextName", context_name_);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void PKCSKeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    const auto contextName = node.get_child_optional("ContextName");
    EXCEPTION_ASSERT_WITH_LOG(contextName, LibLogicalAccessException,
                              "This PKCS#11 key was saved by an older version, with its own "
                              "connection settings. It must be created again with a key "
                              "storage context.");
    set_context_name(contextName->get_value<std::string>());
    pkcs_object_id_ = BufferHelper::fromHexString(
        node.get_child("KeyIdentity").get_value<std::string>(""));
}
}

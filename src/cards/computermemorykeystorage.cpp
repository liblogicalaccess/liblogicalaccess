/**
 * \file computermemorykeystorage.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Computer memory key storage.
 */

#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
ComputerMemoryKeyStorage::ComputerMemoryKeyStorage()
{
}

KeyStorageType ComputerMemoryKeyStorage::getType() const
{
    return KST_COMPUTER_MEMORY;
}

ByteVector ComputerMemoryKeyStorage::aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                                std::shared_ptr<Key> key)
{
    ByteVector keyData = key ? key->getData() : ByteVector();
    security::SecureZeroGuard keyGuard{&keyData};
    EXCEPTION_ASSERT_WITH_LOG(keyData.size() == 16 || keyData.size() == 32,
                              LibLogicalAccessException, "Key length is not valid for AES crypto");
    return AESHelper::AESEncrypt(data, keyData, iv);
}

ByteVector ComputerMemoryKeyStorage::aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                                std::shared_ptr<Key> key)
{
    ByteVector keyData = key ? key->getData() : ByteVector();
    security::SecureZeroGuard keyGuard{&keyData};
    EXCEPTION_ASSERT_WITH_LOG(keyData.size() == 16 || keyData.size() == 32,
                              LibLogicalAccessException, "Key length is not valid for AES crypto");
    return AESHelper::AESDecrypt(data, keyData, iv);
}

void ComputerMemoryKeyStorage::diversifyKey(std::shared_ptr<Key> key,
                                             const ByteVector &diversification)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage().get() == this &&
                              key->getKeyDiversification(), LibLogicalAccessException,
                              "Key diversification requires a key in this storage and a diversification method");
    if (diversification.empty())
        return;

    ByteVector diversifiedKey = key->getKeyDiversification()->getDiversifiedKey(key, diversification);
    security::SecureZeroGuard keyGuard{&diversifiedKey};
    EXCEPTION_ASSERT_WITH_LOG(!diversifiedKey.empty() &&
                              (key->getLength() == 0 || diversifiedKey.size() == key->getLength()),
                              LibLogicalAccessException, "Invalid diversified key length");
    key->setData(diversifiedKey);
}

ByteVector ComputerMemoryKeyStorage::exportKeyData(std::shared_ptr<Key> key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage().get() == this,
                              LibLogicalAccessException, "Key does not belong to this storage");
    return key->getData();
}

void ComputerMemoryKeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    KeyStorage::serialize(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void ComputerMemoryKeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    KeyStorage::unSerialize(node);
}

std::string ComputerMemoryKeyStorage::getDefaultXmlNodeName() const
{
    return "ComputerMemoryKeyStorage";
}
}

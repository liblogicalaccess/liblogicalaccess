/**
 * \file computermemorykeystorage.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Computer memory key storage.
 */

#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
namespace
{
ByteVector tripleDESCrypt(const ByteVector &data, const ByteVector &iv,
                          const std::shared_ptr<Key> &key, bool encrypt)
{
    ByteVector keyData = key ? key->getData() : ByteVector();
    security::SecureZeroGuard keyGuard{&keyData};
    EXCEPTION_ASSERT_WITH_LOG(keyData.size() == 16 || keyData.size() == 24,
                              LibLogicalAccessException, "Key length is not valid for 3DES crypto");
    EXCEPTION_ASSERT_WITH_LOG(iv.size() == 8 && data.size() % 8 == 0, LibLogicalAccessException,
                              "IV or data length is not valid for 3DES crypto");
    if (data.empty())
        return {};
    return encrypt ? DESHelper::DESEncrypt(data, keyData, iv)
                   : DESHelper::DESDecrypt(data, keyData, iv);
}
}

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
    EXCEPTION_ASSERT_WITH_LOG(keyData.size() == 16 || keyData.size() == 24 || keyData.size() == 32,
                              LibLogicalAccessException, "Key length is not valid for AES crypto");
    return AESHelper::AESEncrypt(data, keyData, iv);
}

ByteVector ComputerMemoryKeyStorage::aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                                std::shared_ptr<Key> key)
{
    ByteVector keyData = key ? key->getData() : ByteVector();
    security::SecureZeroGuard keyGuard{&keyData};
    EXCEPTION_ASSERT_WITH_LOG(keyData.size() == 16 || keyData.size() == 24 || keyData.size() == 32,
                              LibLogicalAccessException, "Key length is not valid for AES crypto");
    return AESHelper::AESDecrypt(data, keyData, iv);
}

ByteVector ComputerMemoryKeyStorage::tripleDESEncrypt(const ByteVector &data,
                                                      const ByteVector &iv,
                                                      std::shared_ptr<Key> key)
{
    return tripleDESCrypt(data, iv, key, true);
}

ByteVector ComputerMemoryKeyStorage::tripleDESDecrypt(const ByteVector &data,
                                                      const ByteVector &iv,
                                                      std::shared_ptr<Key> key)
{
    return tripleDESCrypt(data, iv, key, false);
}

ByteVector ComputerMemoryKeyStorage::ecdsaSign(const ByteVector &digest,
                                               std::shared_ptr<Key> key)
{
    ByteVector keyData = key ? key->getData() : ByteVector();
    security::SecureZeroGuard keyGuard{&keyData};
    return p256::sign(keyData, digest);
}

ByteVector ComputerMemoryKeyStorage::getECPublicKey(std::shared_ptr<Key> key)
{
    ByteVector keyData = key ? key->getData() : ByteVector();
    security::SecureZeroGuard keyGuard{&keyData};
    return p256::getPublicKey(keyData);
}

void ComputerMemoryKeyStorage::diversifyKey(std::shared_ptr<Key> key,
                                             const ByteVector &diversification)
{
    diversifyKeyToMemory(key, diversification, false);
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

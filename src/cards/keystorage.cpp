/**
 * \file keystorage.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Key storage base class.
 */

#include <logicalaccess/myexception.hpp>
#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/cards/calypsosamkeystorage.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/cards/readermemorykeystorage.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/cards/pkcskeystorage.hpp>
#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/key.hpp>

namespace logicalaccess
{
ByteVector KeyStorage::aesEncrypt(const ByteVector &, const ByteVector &,
                                  std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "AES encryption is not supported by this key storage");
}

ByteVector KeyStorage::aesDecrypt(const ByteVector &, const ByteVector &,
                                  std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "AES decryption is not supported by this key storage");
}

ByteVector KeyStorage::aesCmac(const ByteVector &data, std::shared_ptr<Key> key)
{
    return openssl::CMACCrypto::aesCmac(
        data, [this, key](const ByteVector &input, const ByteVector &iv) {
            return aesEncrypt(input, iv, key);
        });
}

ByteVector KeyStorage::tripleDESEncrypt(const ByteVector &, const ByteVector &,
                                        std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "3DES encryption is not supported by this key storage");
}

ByteVector KeyStorage::tripleDESDecrypt(const ByteVector &, const ByteVector &,
                                        std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "3DES decryption is not supported by this key storage");
}

ByteVector KeyStorage::ecdsaSign(const ByteVector &, std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "ECDSA signatures are not supported by this key storage");
}

ByteVector KeyStorage::getECPublicKey(std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "Elliptic curve keys are not supported by this key storage");
}

void KeyStorage::diversifyKey(std::shared_ptr<Key> key, const ByteVector &diversification)
{
    diversifyKeyToMemory(key, diversification, true);
}

void KeyStorage::diversifyKeyToMemory(std::shared_ptr<Key> key,
                                      const ByteVector &diversification, bool replaceStorage)
{
    auto storage = key ? key->getKeyStorage() : nullptr;
    EXCEPTION_ASSERT_WITH_LOG(key && storage.get() == this &&
                              key->getKeyDiversification(), LibLogicalAccessException,
                              "Key diversification requires a key in this storage and a diversification method");
    if (diversification.empty())
        return;
    EXCEPTION_ASSERT_WITH_LOG(!replaceStorage || key->getKeyDiversification()->usesKeyStorage(),
                              LibLogicalAccessException,
                              "Key diversification does not support key storage operations.");
    ByteVector derived = key->getKeyDiversification()->getDiversifiedKey(key, diversification);
    security::SecureZeroGuard derivedGuard{&derived};
    EXCEPTION_ASSERT_WITH_LOG(!derived.empty() &&
                              (key->getLength() == 0 || derived.size() == key->getLength()),
                              LibLogicalAccessException, "Invalid diversified key length");
    auto derivedStorage = replaceStorage ? std::make_shared<ComputerMemoryKeyStorage>() : nullptr;
    key->setData(derived);
    if (replaceStorage)
        key->setKeyStorage(derivedStorage);
}

ByteVector KeyStorage::exportKeyData(std::shared_ptr<Key>)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "Key export is not supported by this key storage");
}

std::shared_ptr<KeyStorage> KeyStorage::getKeyStorageFromType(KeyStorageType kst)
{
    std::shared_ptr<KeyStorage> ret;

    switch (kst)
    {
    case KST_COMPUTER_MEMORY: ret.reset(new ComputerMemoryKeyStorage()); break;

    case KST_READER_MEMORY: ret.reset(new ReaderMemoryKeyStorage()); break;

    case KST_SAM: ret.reset(new SAMKeyStorage()); break;

    case KST_PKCS: ret.reset(new PKCSKeyStorage()); break;

    case KST_TPM: ret.reset(new TPMKeyStorage()); break;

    case KST_CALYPSO_SAM: ret.reset(new CalypsoSAMKeyStorage()); break;
    }

    return ret;
}

std::string KeyStorage::getMetadata(const std::string &key)
{
    if (!hasMetadata(key))
        throw LibLogicalAccessException("Cannot find metadata named " + key);
    return metadata_[key];
}

bool KeyStorage::hasMetadata(const std::string &key) const
{
    return (metadata_.count(key) > 0);
}

void KeyStorage::addMetadata(const std::string &key, const std::string &value)
{
    metadata_[key] = value;
}

void KeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    boost::property_tree::ptree m;

    for (auto itr = metadata_.begin(); itr != metadata_.end(); ++itr)
    {
        m.put(itr->first, itr->second);
    }
    node.add_child("metadata", m);
    parentNode.add_child("KeyStorage", node);
}

void KeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    boost::property_tree::ptree key_storage = node.get_child("KeyStorage");

    auto n = key_storage.get_child_optional("metadata");
    if (n)
    {
        for (auto const &current_node : *n)
        {
            const std::string pname  = current_node.first;
            const std::string pvalue = current_node.second.data();

            addMetadata(pname, pvalue);
        }
    }
}
}

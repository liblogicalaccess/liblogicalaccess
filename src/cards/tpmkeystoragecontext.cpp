/**
 * \file tpmkeystoragecontext.cpp
 * \brief Connection to the TPM of the computer.
 */

#include <logicalaccess/cards/tpmkeystoragecontext.hpp>
#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include "tpmconnection.hpp"

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
TPMKeyStorageContext::TPMKeyStorageContext(std::string name)
    : KeyStorageContext(std::move(name))
    , connection_(new TPMConnection)
{
}

TPMKeyStorageContext::~TPMKeyStorageContext()
{
    security::secureZeroBuffer(authorization_);
}

void TPMKeyStorageContext::open()
{
    connection_->open();
}

void TPMKeyStorageContext::close()
{
    connection_->close();
}

bool TPMKeyStorageContext::isOpen() const
{
    return connection_->isOpen();
}

std::shared_ptr<KeyStorage> TPMKeyStorageContext::bind(const std::shared_ptr<Key> &key)
{
    const auto storage =
        std::dynamic_pointer_cast<TPMKeyStorage>(key ? key->getKeyStorage() : nullptr);
    EXCEPTION_ASSERT_WITH_LOG(storage, LibLogicalAccessException,
                              "A TPM context requires a key with a TPM key storage.");
    return std::make_shared<TPMKeyStorage>(
        *storage, std::static_pointer_cast<TPMKeyStorageContext>(shared_from_this()));
}

void TPMKeyStorageContext::setAuthorization(const ByteVector &authorization)
{
    ByteVector copy = authorization;
    security::secureZeroBuffer(authorization_);
    authorization_ = std::move(copy);
}

ByteVector TPMKeyStorageContext::aesCrypt(uint32_t handle, const ByteVector &objectName,
                                          const ByteVector &authorization, size_t keyLength,
                                          const ByteVector &data, const ByteVector &iv,
                                          bool encrypt)
{
    return connection_->aesCrypt({handle, objectName},
                                 authorization.empty() ? authorization_ : authorization,
                                 keyLength, data, iv, encrypt);
}

ByteVector TPMKeyStorageContext::ecdsaSign(uint32_t handle, const ByteVector &objectName,
                                           const ByteVector &authorization,
                                           const ByteVector &digest)
{
    return connection_->ecdsaSign({handle, objectName},
                                  authorization.empty() ? authorization_ : authorization,
                                  digest);
}

ByteVector TPMKeyStorageContext::getECPublicKey(uint32_t handle, const ByteVector &objectName)
{
    return connection_->getECPublicKey({handle, objectName});
}

void TPMKeyStorageContext::serializeSettings(boost::property_tree::ptree &)
{
    // Only the name, which the base class writes.
}

void TPMKeyStorageContext::unSerializeSettings(boost::property_tree::ptree &)
{
    close();
    setAuthorization({});
}
}

#include <logicalaccess/services/ecdsa_crypto_service.hpp>

#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
ByteVector ECDSACryptoService::getPublicKey(const std::shared_ptr<P256Key> &key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage(), LibLogicalAccessException,
                              "No key or key storage.");
    const auto publicKey = !key->getPublicKey().empty()
                               ? key->getPublicKey()
                               : key->getKeyStorage()->getECPublicKey(key);
    EXCEPTION_ASSERT_WITH_LOG(p256::isPublicKey(publicKey), LibLogicalAccessException,
                              "The key is not a P-256 key.");
    return publicKey;
}

ByteVector ECDSACryptoService::sign(const ByteVector &data,
                                    const std::shared_ptr<P256Key> &key)
{
    const auto publicKey = getPublicKey(key);
    const auto digest    = openssl::SHA256Hash(data);
    const auto signature = key->getKeyStorage()->ecdsaSign(digest, key);
    EXCEPTION_ASSERT_WITH_LOG(p256::verify(publicKey, digest, signature),
                              LibLogicalAccessException,
                              "The key storage didn't sign with the expected key.");
    return signature;
}
}

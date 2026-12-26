/**
 * \file globalplatformreceipt.cpp
 * \brief Proof that a GlobalPlatform card did an operation.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformreceipt.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformkey.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>

namespace logicalaccess
{
bool GlobalPlatformReceipt::verify(const std::shared_ptr<GlobalPlatformKey> &key) const
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->isAES(), LibLogicalAccessException,
                              "The receipts need an AES key or a P-256 public key.");
    return isPresent() && AESCryptoService().aes_cmac(signedData, key) == signature;
}

bool GlobalPlatformReceipt::verify(const ByteVector &publicKey) const
{
    EXCEPTION_ASSERT_WITH_LOG(p256::isPublicKey(publicKey), LibLogicalAccessException,
                              "This is not a P-256 public key.");
    return isPresent() &&
           p256::verify(publicKey, openssl::SHA256Hash(signedData), signature);
}
}

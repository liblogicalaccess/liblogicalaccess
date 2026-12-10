#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include "logicalaccess/services/aes_crypto_service.hpp"
#include "logicalaccess/key.hpp"

namespace logicalaccess
{

ByteVector AESCryptoService::aes_encrypt(const ByteVector &data, const ByteVector &iv,
                                         std::shared_ptr<Key> key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage(), LibLogicalAccessException,
                              "No key or key storage.");
    return key->getKeyStorage()->aesEncrypt(data, adjust_iv(iv), key);
}

ByteVector AESCryptoService::aes_decrypt(const ByteVector &data, const ByteVector &iv,
                                         std::shared_ptr<Key> key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage(), LibLogicalAccessException,
                              "No key or key storage.");
    return key->getKeyStorage()->aesDecrypt(data, adjust_iv(iv), key);
}

ByteVector AESCryptoService::aes_cmac(const ByteVector &data, std::shared_ptr<Key> key)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage(), LibLogicalAccessException,
                              "No key or key storage.");
    ByteVector mac = key->getKeyStorage()->aesCmac(data, key);
    EXCEPTION_ASSERT_WITH_LOG(mac.size() == 16, LibLogicalAccessException,
                              "Invalid AES-CMAC length.");
    return mac;
}

ByteVector AESCryptoService::adjust_iv(const ByteVector &iv)
{
    if (iv.empty())
        return ByteVector(16, 0);

    return iv;
}
}

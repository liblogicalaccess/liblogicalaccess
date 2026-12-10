#pragma once

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
/**
 * Stateless service to perform AES cryptography against Key.
 *
 * The service delegates to the key storage's AES capability.
 */
class LLA_CORE_API AESCryptoService
{
  public:
    ByteVector aes_encrypt(const ByteVector &data, const ByteVector &iv,
                           std::shared_ptr<Key> key);

    ByteVector aes_decrypt(const ByteVector &data, const ByteVector &iv,
                           std::shared_ptr<Key> key);

    ByteVector aes_cmac(const ByteVector &data, std::shared_ptr<Key> key);

  private:
    // Adjust IV. If `iv` is empty vector, return an full zero iv.
    ByteVector adjust_iv(const ByteVector &iv);

};

/**
 * Interface that should be implemented by plugin that provide cryptographic
 * service.
 *
 * Instance of this class are loaded the AESCryptoService and
 * the plugin manager in order to use cryptographic backend that match
 * the KeyStorage of a given key.
 */
class LLA_CORE_API IAESCryptoService
{
  public:
    virtual ~IAESCryptoService() = default;
    virtual ByteVector aes_encrypt(const ByteVector &data, const ByteVector &iv,
                                   std::shared_ptr<Key> key) = 0;

    virtual ByteVector aes_decrypt(const ByteVector &data, const ByteVector &iv,
                                   std::shared_ptr<Key> key) = 0;
};
}

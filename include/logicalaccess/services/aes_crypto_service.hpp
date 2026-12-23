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
}

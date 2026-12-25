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
    /**
     * \brief Encrypt with AES-CBC, without padding: the data must be made of complete blocks.
     * \param data The data.
     * \param iv The initialization vector. If it is empty, zeros are used.
     * \param key The key. Its storage does the operation, so it must support AES.
     */
    ByteVector aes_encrypt(const ByteVector &data, const ByteVector &iv,
                           std::shared_ptr<Key> key);

    /**
     * \brief Decrypt with AES-CBC, without removing any padding. See aes_encrypt().
     */
    ByteVector aes_decrypt(const ByteVector &data, const ByteVector &iv,
                           std::shared_ptr<Key> key);

    /**
     * \brief Calculate the AES-CMAC of the data, 16 bytes.
     */
    ByteVector aes_cmac(const ByteVector &data, std::shared_ptr<Key> key);

  private:
    // Adjust IV. If `iv` is empty vector, return an full zero iv.
    ByteVector adjust_iv(const ByteVector &iv);

};
}

/**
 * \file p256.hpp
 * \brief ECDSA signatures with the P-256 curve.
 */

#ifndef LOGICALACCESS_P256_HPP
#define LOGICALACCESS_P256_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/crypto/lla_crypto_api.hpp>

#include <cstddef>

namespace logicalaccess
{
/**
 * Private keys have 32 bytes, public keys 65 bytes (04, x and y), digests 32 bytes and
 * signatures 64 bytes (r and s).
 */
namespace p256
{
constexpr std::size_t PRIVATE_KEY_SIZE = 32;
constexpr std::size_t PUBLIC_KEY_SIZE  = 65;
constexpr std::size_t DIGEST_SIZE      = 32;
constexpr std::size_t SIGNATURE_SIZE   = 64;

/**
 * \brief Get the public key of a private key. Throws if it is not valid.
 */
LLA_CRYPTO_API ByteVector getPublicKey(const ByteVector &privateKey);

/**
 * \brief Whether a public key is a point of the curve.
 */
LLA_CRYPTO_API bool isPublicKey(const ByteVector &publicKey);

/**
 * \brief Sign a digest, such as the SHA-256 of a message.
 */
LLA_CRYPTO_API ByteVector sign(const ByteVector &privateKey, const ByteVector &digest);

/**
 * \brief Whether a signature is the one of a digest. False if a parameter is malformed.
 */
LLA_CRYPTO_API bool verify(const ByteVector &publicKey, const ByteVector &digest,
                           const ByteVector &signature);
}
}

#endif /* LOGICALACCESS_P256_HPP */

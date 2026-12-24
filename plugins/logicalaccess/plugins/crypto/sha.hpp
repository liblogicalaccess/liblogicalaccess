/**
 * \file sha.hpp
 * \author Julien KAUFFMANN <julien.kauffmann@freelan.org>
 * \brief Hash functions.
 */

#ifndef SHA_HPP
#define SHA_HPP

#include <vector>
#include <cstdint>
#include <iostream>
#include <logicalaccess/lla_fwd.hpp>
#include "logicalaccess/plugins/crypto/lla_crypto_api.hpp"

namespace logicalaccess
{
namespace openssl
{
/**
 * \brief Get a SHA-256 hash.
 * \param buffer The buffer to get the hash from.
 * \return The hash.
 */
LLA_CRYPTO_API ByteVector SHA256Hash(const ByteVector &buffer);

/**
 * \brief Get a SHA-256 hash.
 * \param str The string to get the hash from.
 * \return The hash.
 */
LLA_CRYPTO_API ByteVector SHA256Hash(const std::string &str);

/**
 * Compute the sha1 hash of `in`.
 */
LLA_CRYPTO_API ByteVector SHA1Hash(const ByteVector &in);

/**
 * Compute the sha512 hash of `in`.
 */
LLA_CRYPTO_API ByteVector SHA512Hash(const ByteVector &in);

/**
 * Compute the md5 hash of `in`. Only to detect errors: md5 is broken as a security measure.
 */
LLA_CRYPTO_API ByteVector MD5Hash(const ByteVector &in);
}
}

#endif /* SHA_HPP */
/**
 * \file sha.cpp
 * \author Julien K. <julien-dev@islog.com>
 * \brief SHA hash functions.
 */

#include <logicalaccess/plugins/crypto/sha.hpp>

#include <openssl/evp.h>
#include <logicalaccess/plugins/crypto/openssl_exception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace openssl
{
namespace
{
ByteVector hash(const EVP_MD *algorithm, const void *data, size_t size)
{
    ByteVector result(EVP_MAX_MD_SIZE);
    unsigned int length = 0;
    // Fails when the configuration of OpenSSL forbids the algorithm (FIPS).
    EXCEPTION_ASSERT_WITH_LOG(
        EVP_Digest(data, size, result.data(), &length, algorithm, nullptr) == 1,
        OpenSSLException, "Cannot calculate the hash.");
    result.resize(length);
    return result;
}
}

ByteVector SHA256Hash(const ByteVector &buffer)
{
    return hash(EVP_sha256(), buffer.data(), buffer.size());
}

ByteVector SHA256Hash(const std::string &str)
{
    return hash(EVP_sha256(), str.data(), str.size());
}

ByteVector SHA1Hash(const ByteVector &in)
{
    return hash(EVP_sha1(), in.data(), in.size());
}

ByteVector SHA512Hash(const ByteVector &in)
{
    return hash(EVP_sha512(), in.data(), in.size());
}

ByteVector MD5Hash(const ByteVector &in)
{
    return hash(EVP_md5(), in.data(), in.size());
}
}
}

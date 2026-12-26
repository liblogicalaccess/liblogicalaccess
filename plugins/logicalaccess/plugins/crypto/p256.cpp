/**
 * \file p256.cpp
 * \brief ECDSA signatures with the P-256 curve.
 */

#include <logicalaccess/plugins/crypto/p256.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/param_build.h>

#include <memory>

namespace logicalaccess
{
namespace p256
{
namespace
{
constexpr int NUMBER_SIZE = 32;

template <typename T, void (*Free)(T *)>
struct Deleter
{
    void operator()(T *value) const
    {
        Free(value);
    }
};

using Group     = std::unique_ptr<EC_GROUP, Deleter<EC_GROUP, EC_GROUP_free>>;
using Point     = std::unique_ptr<EC_POINT, Deleter<EC_POINT, EC_POINT_free>>;
using Number    = std::unique_ptr<BIGNUM, Deleter<BIGNUM, BN_clear_free>>;
using Signature = std::unique_ptr<ECDSA_SIG, Deleter<ECDSA_SIG, ECDSA_SIG_free>>;
using PKey      = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY, EVP_PKEY_free>>;
using PKeyContext =
    std::unique_ptr<EVP_PKEY_CTX, Deleter<EVP_PKEY_CTX, EVP_PKEY_CTX_free>>;
using Parameters = std::unique_ptr<OSSL_PARAM, Deleter<OSSL_PARAM, OSSL_PARAM_free>>;
using ParameterBuilder =
    std::unique_ptr<OSSL_PARAM_BLD, Deleter<OSSL_PARAM_BLD, OSSL_PARAM_BLD_free>>;

void check(bool condition, const std::string &message)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException, message);
}

Group createGroup()
{
    Group group(EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1));
    check(group != nullptr, "The P-256 curve isn't available.");
    return group;
}

Number toNumber(const unsigned char *data)
{
    Number number(BN_bin2bn(data, NUMBER_SIZE, nullptr));
    check(number != nullptr, "Can't create a P-256 number.");
    return number;
}

/// \param privateKey Null for a public key only.
PKey createKey(const ByteVector &publicKey, const BIGNUM *privateKey)
{
    const ParameterBuilder builder(OSSL_PARAM_BLD_new());
    check(builder &&
              OSSL_PARAM_BLD_push_utf8_string(builder.get(), OSSL_PKEY_PARAM_GROUP_NAME,
                                              SN_X9_62_prime256v1, 0) == 1 &&
              OSSL_PARAM_BLD_push_octet_string(builder.get(), OSSL_PKEY_PARAM_PUB_KEY,
                                               publicKey.data(), publicKey.size()) == 1 &&
              (!privateKey ||
               OSSL_PARAM_BLD_push_BN(builder.get(), OSSL_PKEY_PARAM_PRIV_KEY,
                                      privateKey) == 1),
          "Can't describe a P-256 key.");
    const Parameters parameters(OSSL_PARAM_BLD_to_param(builder.get()));
    const PKeyContext context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr));
    EVP_PKEY *key = nullptr;
    check(parameters && context && EVP_PKEY_fromdata_init(context.get()) == 1 &&
              EVP_PKEY_fromdata(context.get(), &key,
                                privateKey ? EVP_PKEY_KEYPAIR : EVP_PKEY_PUBLIC_KEY,
                                parameters.get()) == 1,
          "Can't create a P-256 key.");
    return PKey(key);
}
}

ByteVector getPublicKey(const ByteVector &privateKey)
{
    check(privateKey.size() == PRIVATE_KEY_SIZE, "A P-256 private key has 32 bytes.");
    const auto group  = createGroup();
    const auto number = toNumber(privateKey.data());
    const Point point(EC_POINT_new(group.get()));
    check(point && !BN_is_zero(number.get()) &&
              BN_cmp(number.get(), EC_GROUP_get0_order(group.get())) < 0,
          "Bad P-256 private key.");
    ByteVector result(PUBLIC_KEY_SIZE);
    check(EC_POINT_mul(group.get(), point.get(), number.get(), nullptr, nullptr,
                       nullptr) == 1 &&
              EC_POINT_point2oct(group.get(), point.get(), POINT_CONVERSION_UNCOMPRESSED,
                                 result.data(), result.size(), nullptr) == result.size(),
          "Can't compute a P-256 public key.");
    return result;
}

bool isPublicKey(const ByteVector &publicKey)
{
    if (publicKey.size() != PUBLIC_KEY_SIZE || publicKey[0] != 0x04)
        return false;
    const auto group = createGroup();
    const Point point(EC_POINT_new(group.get()));
    // It also checks that the point is on the curve.
    return point && EC_POINT_oct2point(group.get(), point.get(), publicKey.data(),
                                       publicKey.size(), nullptr) == 1;
}

ByteVector sign(const ByteVector &privateKey, const ByteVector &digest)
{
    check(digest.size() == DIGEST_SIZE, "The digest to sign has 32 bytes.");
    const auto publicKey = getPublicKey(privateKey);
    const auto key       = createKey(publicKey, toNumber(privateKey.data()).get());

    const PKeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr));
    size_t size = 0;
    check(context && EVP_PKEY_sign_init(context.get()) == 1 &&
              EVP_PKEY_sign(context.get(), nullptr, &size, digest.data(),
                            digest.size()) == 1,
          "Can't start a P-256 signature.");
    ByteVector der(size);
    check(EVP_PKEY_sign(context.get(), der.data(), &size, digest.data(), digest.size()) ==
              1,
          "Can't compute a P-256 signature.");

    const unsigned char *input = der.data();
    const Signature signature(d2i_ECDSA_SIG(nullptr, &input, static_cast<long>(size)));
    ByteVector result(SIGNATURE_SIZE);
    check(signature &&
              BN_bn2binpad(ECDSA_SIG_get0_r(signature.get()), result.data(),
                           NUMBER_SIZE) == NUMBER_SIZE &&
              BN_bn2binpad(ECDSA_SIG_get0_s(signature.get()), result.data() + NUMBER_SIZE,
                           NUMBER_SIZE) == NUMBER_SIZE,
          "Can't encode a P-256 signature.");
    return result;
}

bool verify(const ByteVector &publicKey, const ByteVector &digest,
            const ByteVector &signature)
{
    if (!isPublicKey(publicKey) || digest.size() != DIGEST_SIZE ||
        signature.size() != SIGNATURE_SIZE)
        return false;

    auto r = toNumber(signature.data());
    auto s = toNumber(signature.data() + NUMBER_SIZE);
    const Signature value(ECDSA_SIG_new());
    check(value && ECDSA_SIG_set0(value.get(), r.get(), s.get()) == 1,
          "Can't read a P-256 signature.");
    // The signature owns them now.
    r.release();
    s.release();
    unsigned char *der = nullptr;
    const int size     = i2d_ECDSA_SIG(value.get(), &der);
    check(size > 0, "Can't encode a P-256 signature.");
    const ByteVector encoded(der, der + size);
    OPENSSL_free(der);

    const auto key = createKey(publicKey, nullptr);
    const PKeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr));
    check(context && EVP_PKEY_verify_init(context.get()) == 1,
          "Can't check a P-256 signature.");
    return EVP_PKEY_verify(context.get(), encoded.data(), encoded.size(), digest.data(),
                           digest.size()) == 1;
}
}
}

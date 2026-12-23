/**
 * \file pivverifier.cpp
 * \brief Optional checks that a PIV card, or a card sharing its data such as TWIC, is genuine.
 */

#include <logicalaccess/plugins/cards/iso7816/pivverifier.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <algorithm>
#include <ctime>
#include <string>

#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>

namespace logicalaccess
{
namespace
{
template <typename T, void (*Free)(T *)>
struct Deleter
{
    void operator()(T *ptr) const
    {
        Free(ptr);
    }
};

struct BioDeleter
{
    void operator()(BIO *bio) const
    {
        BIO_free(bio);
    }
};

struct SignersDeleter
{
    // The certificates are owned by the CMS structure.
    void operator()(STACK_OF(X509) * certificates) const
    {
        sk_X509_free(certificates);
    }
};

using BioPtr      = std::unique_ptr<BIO, BioDeleter>;
using CmsPtr      = std::unique_ptr<CMS_ContentInfo, Deleter<CMS_ContentInfo, CMS_ContentInfo_free>>;
using EvpKeyPtr   = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY, EVP_PKEY_free>>;
using EvpKeyCtxPtr = std::unique_ptr<EVP_PKEY_CTX, Deleter<EVP_PKEY_CTX, EVP_PKEY_CTX_free>>;
using NamesPtr    = std::unique_ptr<GENERAL_NAMES, Deleter<GENERAL_NAMES, GENERAL_NAMES_free>>;
using SignersPtr  = std::unique_ptr<STACK_OF(X509), SignersDeleter>;
using StoreCtxPtr = std::unique_ptr<X509_STORE_CTX, Deleter<X509_STORE_CTX, X509_STORE_CTX_free>>;
using StorePtr    = std::unique_ptr<X509_STORE, Deleter<X509_STORE, X509_STORE_free>>;
using UsagesPtr =
    std::unique_ptr<EXTENDED_KEY_USAGE, Deleter<EXTENDED_KEY_USAGE, EXTENDED_KEY_USAGE_free>>;
using X509Ptr = std::unique_ptr<X509, Deleter<X509, X509_free>>;

/* See FIPS 201-3, appendix B.1. */
const char *const CHUID_SECURITY_OBJECT_OID = "2.16.840.1.101.3.6.1";
const char *const FASCN_OID                 = "2.16.840.1.101.3.6.6";
const char *const CONTENT_SIGNING_OID       = "2.16.840.1.101.3.6.7";

const uint8_t TAG_CERTIFICATE_INFORMATION = 0x71;

void check(bool ok, const std::string &message)
{
    EXCEPTION_ASSERT_WITH_LOG(ok, LibLogicalAccessException, message);
}

std::string toText(const ASN1_OBJECT *object)
{
    char oid[80] = {};
    OBJ_obj2txt(oid, sizeof(oid), object, 1);
    return oid;
}

X509Ptr loadCertificate(const ByteVector &data)
{
    X509Ptr certificate;
    if (!data.empty() && data[0] == '-')
    {
        BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
        certificate.reset(bio ? PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr) : nullptr);
    }
    else
    {
        const unsigned char *ptr = data.data();
        certificate.reset(d2i_X509(nullptr, &ptr, static_cast<long>(data.size())));
    }
    ERR_clear_error();
    return certificate;
}

bool isContentSigner(X509 *certificate)
{
    UsagesPtr usages(static_cast<EXTENDED_KEY_USAGE *>(
        X509_get_ext_d2i(certificate, NID_ext_key_usage, nullptr, nullptr)));
    for (int i = 0; usages && i < sk_ASN1_OBJECT_num(usages.get()); ++i)
    {
        if (toText(sk_ASN1_OBJECT_value(usages.get(), i)) == CONTENT_SIGNING_OID)
            return true;
    }
    return false;
}

ByteVector getFASCN(X509 *certificate)
{
    NamesPtr names(static_cast<GENERAL_NAMES *>(
        X509_get_ext_d2i(certificate, NID_subject_alt_name, nullptr, nullptr)));
    for (int i = 0; names && i < sk_GENERAL_NAME_num(names.get()); ++i)
    {
        const GENERAL_NAME *name = sk_GENERAL_NAME_value(names.get(), i);
        if (name->type != GEN_OTHERNAME || toText(name->d.otherName->type_id) != FASCN_OID ||
            name->d.otherName->value->type != V_ASN1_OCTET_STRING)
            continue;
        const ASN1_STRING *value  = name->d.otherName->value->value.octet_string;
        const unsigned char *data = ASN1_STRING_get0_data(value);
        return ByteVector(data, data + ASN1_STRING_length(value));
    }
    return {};
}
}

struct PIVCardChallenge::Impl
{
    EvpKeyPtr key;
    const EVP_MD *digest = nullptr;
    ByteVector hash;
    uint8_t algorithm = 0;
};

PIVCardChallenge::PIVCardChallenge()
    : impl_(new Impl)
{
}

PIVCardChallenge::~PIVCardChallenge() = default;

uint8_t PIVCardChallenge::getAlgorithm() const
{
    return impl_->algorithm;
}

ByteVector PIVCardChallenge::getData() const
{
    if (EVP_PKEY_get_base_id(impl_->key.get()) != EVP_PKEY_RSA)
        return impl_->hash;

    // PKCS #1 v1.5: the card only does the private key operation. DigestInfo of SHA-256:
    const ByteVector info = {0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
                             0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
    ByteVector data(static_cast<size_t>(EVP_PKEY_get_size(impl_->key.get())), 0xFF);
    data[0] = 0x00;
    data[1] = 0x01;
    std::copy(impl_->hash.begin(), impl_->hash.end(), data.end() - impl_->hash.size());
    const auto infoBegin = data.end() - impl_->hash.size() - info.size();
    std::copy(info.begin(), info.end(), infoBegin);
    *(infoBegin - 1) = 0x00;
    return data;
}

bool PIVCardChallenge::verify(const ByteVector &signature) const
{
    EvpKeyCtxPtr ctx(EVP_PKEY_CTX_new(impl_->key.get(), nullptr));
    check(ctx && EVP_PKEY_verify_init(ctx.get()) == 1 &&
              EVP_PKEY_CTX_set_signature_md(ctx.get(), impl_->digest) == 1 &&
              (EVP_PKEY_get_base_id(impl_->key.get()) != EVP_PKEY_RSA ||
               EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_PKCS1_PADDING) == 1),
          "Cannot initialize the verification of the card.");
    const bool valid = EVP_PKEY_verify(ctx.get(), signature.data(), signature.size(),
                                       impl_->hash.data(), impl_->hash.size()) == 1;
    ERR_clear_error();
    return valid;
}

struct PIVVerifier::Impl
{
    std::vector<X509Ptr> trusted;
    std::time_t now = 0;

    void verifyCertificate(X509 *certificate) const
    {
        // During a transition, several authorities have the same name with different keys.
        std::string error = "it was not issued by a trusted authority";
        for (const auto &authority : trusted)
        {
            if (X509_check_issued(authority.get(), certificate) != X509_V_OK)
                continue;

            StorePtr store(X509_STORE_new());
            StoreCtxPtr ctx(X509_STORE_CTX_new());
            check(store && ctx && X509_STORE_add_cert(store.get(), authority.get()) == 1 &&
                      X509_STORE_CTX_init(ctx.get(), store.get(), certificate, nullptr) == 1,
                  "Cannot initialize the certificate verification.");
            // The authority is trusted by itself, although it may not be self-signed.
            X509_STORE_CTX_set_flags(ctx.get(), X509_V_FLAG_PARTIAL_CHAIN);
            X509_STORE_CTX_set_time(ctx.get(), 0, now);
            const bool valid = X509_verify_cert(ctx.get()) == 1;
            const int reason = X509_STORE_CTX_get_error(ctx.get());
            ERR_clear_error();
            if (valid)
                return;
            error = X509_verify_cert_error_string(reason);
        }
        check(false, "The certificate is not trusted: " + error + ".");
    }
};

PIVVerifier::PIVVerifier(const std::vector<ByteVector> &trustedCertificates,
                         std::chrono::system_clock::time_point now)
    : impl_(new Impl)
{
    impl_->now = std::chrono::system_clock::to_time_t(now);
    for (const auto &data : trustedCertificates)
    {
        impl_->trusted.push_back(loadCertificate(data));
        check(impl_->trusted.back() != nullptr, "Invalid trusted certificate.");
    }
}

PIVVerifier::~PIVVerifier() = default;

void PIVVerifier::verifyCHUID(const PIVDataObject &chuid) const
{
    const ByteVector signature = chuid.get(PIV_TAG_ISSUER_SIGNATURE);
    const unsigned char *ptr   = signature.data();
    CmsPtr cms(d2i_CMS_ContentInfo(nullptr, &ptr, static_cast<long>(signature.size())));
    ERR_clear_error();
    check(cms && OBJ_obj2nid(CMS_get0_type(cms.get())) == NID_pkcs7_signed,
          "The signature of the CHUID is not a signed message.");
    check(toText(CMS_get0_eContentType(cms.get())) == CHUID_SECURITY_OBJECT_OID,
          "The signature is not the one of a CHUID.");
    check(CMS_is_detached(cms.get()) == 1, "The signature of the CHUID has its own content.");

    const ByteVector content = chuid.getContentWithout(PIV_TAG_ISSUER_SIGNATURE);
    BioPtr bio(BIO_new_mem_buf(content.data(), static_cast<int>(content.size())));
    check(bio != nullptr, "Cannot initialize the verification of the CHUID.");
    // The certificate is checked separately.
    const bool valid = CMS_verify(cms.get(), nullptr, nullptr, bio.get(), nullptr,
                                  CMS_NO_SIGNER_CERT_VERIFY | CMS_BINARY) == 1;
    SignersPtr signers(valid ? CMS_get0_signers(cms.get()) : nullptr);
    ERR_clear_error();
    check(signers != nullptr, "The signature of the CHUID is wrong.");
    check(sk_X509_num(signers.get()) == 1, "The CHUID must have a single signer.");

    X509 *signer = sk_X509_value(signers.get(), 0);
    impl_->verifyCertificate(signer);
    // The authority also certifies the keys of the cards, which sign any challenge.
    check(isContentSigner(signer), "The signer of the CHUID is not allowed to issue cards.");
}

bool PIVVerifier::isExpired(const PIVDataObject &chuid) const
{
    std::tm date = {};
#ifdef _WIN32
    const bool ok = gmtime_s(&date, &impl_->now) == 0;
#else
    const bool ok = gmtime_r(&impl_->now, &date) != nullptr;
#endif
    char today[9] = {};
    check(ok && std::strftime(today, sizeof(today), "%Y%m%d", &date) == 8,
          "Cannot get the current date.");
    return chuid.getExpirationDate() < today;
}

std::unique_ptr<PIVCardChallenge>
PIVVerifier::createChallenge(const PIVDataObject &certificate, const PIVDataObject &chuid) const
{
    if (certificate.has(TAG_CERTIFICATE_INFORMATION))
    {
        const ByteVector information = certificate.get(TAG_CERTIFICATE_INFORMATION);
        check(information.empty() || (information[0] & 0x03) == 0,
              "Compressed certificates are not supported.");
    }
    const auto x509 = loadCertificate(certificate.get(PIV_TAG_CERTIFICATE));
    check(x509 != nullptr, "Invalid card authentication certificate.");
    impl_->verifyCertificate(x509.get());

    // Otherwise a copied CHUID could be used with the key of another genuine card.
    const ByteVector fascn = getFASCN(x509.get());
    check(!fascn.empty() && fascn == chuid.get(PIV_TAG_FASCN),
          "The card authentication certificate belongs to another card.");

    std::unique_ptr<PIVCardChallenge> challenge(new PIVCardChallenge);
    auto &impl = *challenge->impl_;
    impl.key.reset(X509_get_pubkey(x509.get()));
    impl.digest = EVP_sha256();
    const int type = impl.key ? EVP_PKEY_get_base_id(impl.key.get()) : EVP_PKEY_NONE;
    const int bits = impl.key ? EVP_PKEY_get_bits(impl.key.get()) : 0;
    char curve[32] = {};
    if (type == EVP_PKEY_EC)
        EVP_PKEY_get_group_name(impl.key.get(), curve, sizeof(curve), nullptr);
    ERR_clear_error();

    if (type == EVP_PKEY_RSA && bits == 2048)
        impl.algorithm = 0x07;
    else if (type == EVP_PKEY_RSA && bits == 3072)
        impl.algorithm = 0x05;
    else if (OBJ_txt2nid(curve) == NID_X9_62_prime256v1)
        impl.algorithm = 0x11;
    else if (OBJ_txt2nid(curve) == NID_secp384r1)
    {
        impl.algorithm = 0x14;
        impl.digest    = EVP_sha384();
    }
    check(impl.algorithm != 0, "Unsupported card authentication key.");

    impl.hash.resize(static_cast<size_t>(EVP_MD_get_size(impl.digest)));
    check(RAND_bytes(impl.hash.data(), static_cast<int>(impl.hash.size())) == 1,
          "Cannot generate a challenge.");
    return challenge;
}
}

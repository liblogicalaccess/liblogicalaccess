#include <logicalaccess/plugins/cards/epass/epasssecurityobject.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>

#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <openssl/x509v3.h>

using namespace logicalaccess;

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

using CmsPtr      = std::unique_ptr<CMS_ContentInfo, Deleter<CMS_ContentInfo, CMS_ContentInfo_free>>;
using X509Ptr     = std::unique_ptr<X509, Deleter<X509, X509_free>>;
using CrlPtr      = std::unique_ptr<X509_CRL, Deleter<X509_CRL, X509_CRL_free>>;
using StorePtr    = std::unique_ptr<X509_STORE, Deleter<X509_STORE, X509_STORE_free>>;
using StoreCtxPtr = std::unique_ptr<X509_STORE_CTX, Deleter<X509_STORE_CTX, X509_STORE_CTX_free>>;
using ObjectPtr   = std::unique_ptr<ASN1_OBJECT, Deleter<ASN1_OBJECT, ASN1_OBJECT_free>>;
using BioPtr      = std::unique_ptr<BIO, BioDeleter>;
using SignersPtr  = std::unique_ptr<STACK_OF(X509), SignersDeleter>;

const char *const LDS_SECURITY_OBJECT_OID = "2.23.136.1.1.1";

void check(bool ok, const char *message)
{
    EXCEPTION_ASSERT_WITH_LOG(ok, LibLogicalAccessException, message);
}

X509Ptr load_certificate(const ByteVector &data)
{
    X509Ptr certificate;
    if (!data.empty() && data[0] == '-')
    {
        BioPtr bio(BIO_new_mem_buf(data.data(), static_cast<int>(data.size())));
        certificate.reset(bio ? PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr)
                              : nullptr);
    }
    else
    {
        const unsigned char *ptr = data.data();
        certificate.reset(d2i_X509(nullptr, &ptr, static_cast<long>(data.size())));
    }
    ERR_clear_error();
    return certificate;
}

/**
 * ICAO Doc 9303-12 requires explicit elliptic curve parameters, but OpenSSL rejects them.
 * They are safe here: the CSCA is one of the trusted certificates, not only a certificate
 * with the same key, and it signs the parameters of the Document Signer.
 */
int accept_explicit_curves(int ok, X509_STORE_CTX *ctx)
{
    if (!ok && X509_STORE_CTX_get_error(ctx) == X509_V_ERR_EC_KEY_EXPLICIT_PARAMS)
    {
        X509_STORE_CTX_set_error(ctx, X509_V_OK);
        return 1;
    }
    return ok;
}

/**
 * Get the hash algorithm of an AlgorithmIdentifier.
 */
const EVP_MD *load_digest(const TLVPtr &algorithm)
{
    const auto fields = TLV::parse_tlvs_der(algorithm->value(), true);
    check(!fields.empty() && fields[0]->tag() == 0x06,
          "Invalid hash algorithm in the Document Security Object.");
    const auto encoded       = fields[0]->compute_der();
    const unsigned char *ptr = encoded.data();
    ObjectPtr object(d2i_ASN1_OBJECT(nullptr, &ptr, static_cast<long>(encoded.size())));
    switch (object ? OBJ_obj2nid(object.get()) : NID_undef)
    {
    case NID_sha1: return EVP_sha1(); // Only for the oldest documents.
    case NID_sha224: return EVP_sha224();
    case NID_sha256: return EVP_sha256();
    case NID_sha384: return EVP_sha384();
    case NID_sha512: return EVP_sha512();
    default:
        THROW_EXCEPTION_WITH_LOG(
            LibLogicalAccessException,
            "Unsupported hash algorithm in the Document Security Object.");
    }
}
}

bool EPassPassiveAuthenticationResult::is_authentic() const
{
    const auto authentic = [this](unsigned char number) {
        return std::find(authentic_data_groups_.begin(), authentic_data_groups_.end(),
                         number) != authentic_data_groups_.end();
    };
    return signature_valid_ && certificate_trusted_ && card_access_valid_ &&
           altered_data_groups_.empty() && authentic(1) && authentic(2);
}

bool EPassPassiveAuthenticationResult::is_chip_genuine() const
{
    // The keys of the chip are only trusted if the Document Security Object is.
    return is_authentic() && chip_status_ == ChipStatus::GENUINE;
}

struct EPassSecurityObject::Impl
{
    CmsPtr cms;
    const EVP_MD *digest = nullptr;
    std::map<unsigned char, ByteVector> hashes;

    /**
     * Get the Document Signer certificates. OpenSSL only knows them once the signature is
     * verified.
     */
    SignersPtr verify() const
    {
        // The certificates are checked separately.
        const bool valid = CMS_verify(cms.get(), nullptr, nullptr, nullptr, nullptr,
                                      CMS_NO_SIGNER_CERT_VERIFY | CMS_BINARY) == 1;
        SignersPtr signers(valid ? CMS_get0_signers(cms.get()) : nullptr);
        ERR_clear_error();
        if (signers && sk_X509_num(signers.get()) < 1)
            signers.reset();
        return signers;
    }
};

EPassSecurityObject::EPassSecurityObject(const ByteVector &raw)
    : impl_(new Impl)
{
    auto data = raw;
    if (!raw.empty() && raw[0] == 0x77)
    {
        const auto root = TLV::parse_tlvs_der(raw, true);
        check(root.size() == 1, "Invalid EF.SOD file.");
        data = root[0]->value();
    }

    const unsigned char *ptr = data.data();
    impl_->cms.reset(d2i_CMS_ContentInfo(nullptr, &ptr, static_cast<long>(data.size())));
    ERR_clear_error();
    check(impl_->cms && OBJ_obj2nid(CMS_get0_type(impl_->cms.get())) == NID_pkcs7_signed,
          "The Document Security Object is not a signed message.");

    char oid[32] = {};
    OBJ_obj2txt(oid, sizeof(oid), CMS_get0_eContentType(impl_->cms.get()), 1);
    check(std::string(oid) == LDS_SECURITY_OBJECT_OID,
          "Unexpected content type in the Document Security Object.");
    auto content = CMS_get0_content(impl_->cms.get());
    check(content != nullptr && *content != nullptr,
          "The Document Security Object is empty.");

    // SEQUENCE { version, hashAlgorithm, dataGroupHashValues, ldsVersionInfo OPTIONAL }
    const unsigned char *bytes = ASN1_STRING_get0_data(*content);
    const auto root            = TLV::parse_tlvs_der(
        ByteVector(bytes, bytes + ASN1_STRING_length(*content)), true);
    check(root.size() == 1 && root[0]->tag() == 0x30,
          "Invalid Document Security Object.");
    const auto fields = TLV::parse_tlvs_der(root[0]->value(), true);
    check(fields.size() >= 3 && fields[0]->tag() == 0x02 && fields[1]->tag() == 0x30 &&
              fields[2]->tag() == 0x30,
          "Invalid Document Security Object.");
    impl_->digest = load_digest(fields[1]);
    for (const auto &entry : TLV::parse_tlvs_der(fields[2]->value(), true))
    {
        const auto hash = TLV::parse_tlvs_der(entry->value(), true);
        check(hash.size() == 2 && hash[0]->tag() == 0x02 && hash[1]->tag() == 0x04,
              "Invalid data group hash.");
        const auto number = hash[0]->value_u1();
        check(number >= 1 && number <= 16 &&
                  impl_->hashes.emplace(number, hash[1]->value()).second,
              "Invalid data group number.");
    }
}

EPassSecurityObject::~EPassSecurityObject() = default;

const std::map<unsigned char, ByteVector> &EPassSecurityObject::get_hashes() const
{
    return impl_->hashes;
}

bool EPassSecurityObject::verify_data_group(unsigned char number,
                                            const ByteVector &raw) const
{
    const auto expected = impl_->hashes.find(number);
    if (expected == impl_->hashes.end())
        return false;

    ByteVector hash(EVP_MAX_MD_SIZE);
    unsigned int size = 0;
    check(EVP_Digest(raw.data(), raw.size(), hash.data(), &size, impl_->digest, nullptr) == 1,
          "Cannot hash the data group.");
    hash.resize(size);
    return hash == expected->second;
}

bool EPassSecurityObject::verify_signature() const
{
    return impl_->verify() != nullptr;
}

void EPassSecurityObject::verify_certificate(
    const std::vector<ByteVector> &csca_certificates, const std::vector<ByteVector> &crls,
    EPassPassiveAuthenticationResult &result,
    std::chrono::system_clock::time_point now) const
{
    result.certificate_trusted_ = false;
    result.revocation_checked_  = false;
    result.signer_country_.clear();

    const auto signers = impl_->verify();
    if (!signers)
    {
        result.errors_.push_back("The Document Signer certificate is unknown.");
        return;
    }
    // ICAO recommends a single signer, so there is no use for more complex rules.
    if (sk_X509_num(signers.get()) != 1)
    {
        result.errors_.push_back("Several Document Signers are not supported.");
        return;
    }
    X509 *signer = sk_X509_value(signers.get(), 0);

    char country[8] = {};
    if (X509_NAME_get_text_by_NID(X509_get_subject_name(signer), NID_countryName, country,
                                  sizeof(country)) > 0)
        result.signer_country_ = country;

    std::vector<CrlPtr> issuer_crls;
    for (const auto &data : crls)
    {
        const unsigned char *ptr = data.data();
        CrlPtr crl(d2i_X509_CRL(nullptr, &ptr, static_cast<long>(data.size())));
        check(crl != nullptr, "Invalid certificate revocation list.");
        if (X509_NAME_cmp(X509_CRL_get_issuer(crl.get()), X509_get_issuer_name(signer)) == 0)
            issuer_crls.push_back(std::move(crl));
    }

    // A country has several CSCA certificates with the same name, hence each one is tried.
    std::string error = "No trusted CSCA certificate for this Document Signer.";
    for (const auto &data : csca_certificates)
    {
        const auto csca = load_certificate(data);
        if (!csca || X509_check_issued(csca.get(), signer) != X509_V_OK)
            continue;

        StorePtr store(X509_STORE_new());
        StoreCtxPtr ctx(X509_STORE_CTX_new());
        check(store && ctx && X509_STORE_add_cert(store.get(), csca.get()) == 1,
              "Cannot initialize the certificate verification.");
        for (const auto &crl : issuer_crls)
            check(X509_STORE_add_crl(store.get(), crl.get()) == 1,
                  "Cannot use the certificate revocation list.");
        check(X509_STORE_CTX_init(ctx.get(), store.get(), signer, nullptr) == 1,
              "Cannot initialize the certificate verification.");

        // The CSCA is a trust anchor even if it is a link certificate, not self-signed.
        unsigned long flags = X509_V_FLAG_PARTIAL_CHAIN;
        if (!issuer_crls.empty())
            flags |= X509_V_FLAG_CRL_CHECK;
        X509_STORE_CTX_set_flags(ctx.get(), flags);
        X509_STORE_CTX_set_time(ctx.get(), 0, std::chrono::system_clock::to_time_t(now));

        X509_STORE_CTX_set_verify_cb(ctx.get(), accept_explicit_curves);

        if (X509_verify_cert(ctx.get()) == 1)
        {
            result.certificate_trusted_ = true;
            result.revocation_checked_  = !issuer_crls.empty();
            break;
        }
        error = std::string("The Document Signer certificate is not trusted: ") +
                X509_verify_cert_error_string(X509_STORE_CTX_get_error(ctx.get()));
    }
    ERR_clear_error();
    if (!result.certificate_trusted_)
        result.errors_.push_back(error);
}

bool EPassSecurityObject::verify_card_access(const ByteVector &card_access,
                                             const ByteVector &dg14)
{
    // Both files contain a SET of SecurityInfo, and EF.DG14 has an additional tag.
    const auto file = TLV::parse_tlvs_der(dg14, true);
    if (file.size() != 1 || file[0]->tag() != 0x6E)
        return false;

    const auto security_infos = [](const ByteVector &data) {
        std::vector<ByteVector> infos;
        const auto set = TLV::parse_tlvs_der(data, true);
        if (set.size() == 1 && set[0]->tag() == 0x31)
        {
            for (const auto &info : TLV::parse_tlvs_der(set[0]->value(), true))
                infos.push_back(info->compute_der());
        }
        return infos;
    };
    const auto announced = security_infos(card_access);
    const auto trusted   = security_infos(file[0]->value());
    return !announced.empty() &&
           std::all_of(announced.begin(), announced.end(), [&](const ByteVector &info) {
               return std::find(trusted.begin(), trusted.end(), info) != trusted.end();
           });
}

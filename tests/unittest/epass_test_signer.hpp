#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/tlv.hpp>

#include <ctime>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

#include <openssl/cms.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/x509v3.h>

/**
 * A minimal document issuer, with a CSCA and a Document Signer.
 */
class EPassTestSigner
{
  public:
    using Bytes   = ByteVector;
    using KeyPtr  = std::shared_ptr<EVP_PKEY>;
    using CertPtr = std::shared_ptr<X509>;

    KeyPtr csca_key = generate_key();
    KeyPtr ds_key   = generate_key();
    CertPtr csca;
    CertPtr ds;

    explicit EPassTestSigner(const char *country = "UT", long ds_days = 365)
    {
        csca = certificate(country, "CSCA", csca_key, nullptr, 1, 3650);
        ds   = certificate(country, "DS", ds_key, csca.get(), 2, ds_days);
    }

    static void check(bool ok)
    {
        if (!ok)
            throw std::runtime_error("Test signer failure.");
    }

    // ICAO requires explicit curve parameters.
    static KeyPtr generate_key()
    {
        std::shared_ptr<EVP_PKEY_CTX> ctx(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr),
                                          EVP_PKEY_CTX_free);
        EVP_PKEY *key = nullptr;
        check(ctx && EVP_PKEY_keygen_init(ctx.get()) == 1 &&
              EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ctx.get(), NID_brainpoolP256r1) == 1 &&
              EVP_PKEY_CTX_set_ec_param_enc(ctx.get(), OPENSSL_EC_EXPLICIT_CURVE) == 1 &&
              EVP_PKEY_keygen(ctx.get(), &key) == 1);
        return KeyPtr(key, EVP_PKEY_free);
    }

    CertPtr certificate(const char *country, const char *name, const KeyPtr &key,
                        X509 *issuer, long serial, long days) const
    {
        CertPtr cert(X509_new(), X509_free);
        check(cert && X509_set_version(cert.get(), 2) == 1);
        ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), serial);
        X509_gmtime_adj(X509_getm_notBefore(cert.get()), -2 * 86400);
        X509_gmtime_adj(X509_getm_notAfter(cert.get()), days * 86400);
        auto subject = X509_get_subject_name(cert.get());
        X509_NAME_add_entry_by_txt(subject, "C", MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char *>(country), -1, -1, 0);
        X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char *>(name), -1, -1, 0);
        X509 *parent = issuer ? issuer : cert.get();
        check(X509_set_issuer_name(cert.get(), X509_get_subject_name(parent)) == 1 &&
              X509_set_pubkey(cert.get(), key.get()) == 1);
        extension(cert.get(), parent, NID_key_usage,
                  issuer ? "critical,digitalSignature" : "critical,keyCertSign,cRLSign");
        if (!issuer)
            extension(cert.get(), parent, NID_basic_constraints, "critical,CA:TRUE,pathlen:0");
        check(X509_sign(cert.get(), csca_key.get(), EVP_sha256()) > 0);
        return cert;
    }

    static void extension(X509 *cert, X509 *issuer, int nid, const char *value)
    {
        X509V3_CTX ctx;
        X509V3_set_ctx(&ctx, issuer, cert, nullptr, nullptr, 0);
        std::shared_ptr<X509_EXTENSION> ext(X509V3_EXT_conf_nid(nullptr, &ctx, nid, value),
                                            X509_EXTENSION_free);
        check(ext && X509_add_ext(cert, ext.get(), -1) == 1);
    }

    template <typename T, typename Encode>
    static Bytes der(T *object, Encode encode)
    {
        unsigned char *data = nullptr;
        const int size      = encode(object, &data);
        check(size > 0);
        Bytes result(data, data + size);
        OPENSSL_free(data);
        return result;
    }

    Bytes csca_der() const { return der(csca.get(), i2d_X509); }

    Bytes crl(bool revoke_ds) const
    {
        std::shared_ptr<X509_CRL> crl(X509_CRL_new(), X509_CRL_free);
        std::shared_ptr<ASN1_TIME> time(ASN1_TIME_new(), ASN1_TIME_free);
        X509_CRL_set_version(crl.get(), 1);
        X509_CRL_set_issuer_name(crl.get(), X509_get_subject_name(csca.get()));
        X509_gmtime_adj(time.get(), -86400);
        X509_CRL_set1_lastUpdate(crl.get(), time.get());
        if (revoke_ds)
        {
            X509_REVOKED *entry = X509_REVOKED_new();
            X509_REVOKED_set_serialNumber(entry, X509_get_serialNumber(ds.get()));
            X509_REVOKED_set_revocationDate(entry, time.get());
            check(X509_CRL_add0_revoked(crl.get(), entry) == 1);
        }
        X509_gmtime_adj(time.get(), 86400);
        X509_CRL_set1_nextUpdate(crl.get(), time.get());
        check(X509_CRL_sign(crl.get(), csca_key.get(), EVP_sha256()) > 0);
        return der(crl.get(), i2d_X509_CRL);
    }

    static Bytes tlv(unsigned char tag, const Bytes &value)
    {
        logicalaccess::TLV object(tag);
        object.value(value);
        return object.compute_der();
    }

    static void append(Bytes &out, const Bytes &data)
    {
        out.insert(out.end(), data.begin(), data.end());
    }

    /**
     * Create EF.SOD for the files, by data group number.
     */
    Bytes sod(const std::map<unsigned char, Bytes> &files, const char *digest = "SHA256",
              const char *content_type = "2.23.136.1.1.1") const
    {
        const EVP_MD *md = EVP_get_digestbyname(digest);
        Bytes hashes;
        for (const auto &file : files)
        {
            Bytes hash(EVP_MD_get_size(md));
            check(EVP_Digest(file.second.data(), file.second.size(), hash.data(), nullptr, md,
                             nullptr) == 1);
            Bytes entry = {0x02, 0x01, file.first};
            append(entry, tlv(0x04, hash));
            append(hashes, tlv(0x30, entry));
        }
        Bytes content = {0x02, 0x01, 0x00};
        append(content, tlv(0x30, der(OBJ_nid2obj(EVP_MD_get_type(md)), i2d_ASN1_OBJECT)));
        append(content, tlv(0x30, hashes));
        return tlv(0x77, sign(tlv(0x30, content), content_type));
    }

    /**
     * Create EF.CardSecurity for a SET of SecurityInfo.
     */
    Bytes card_security(const Bytes &infos) const
    {
        return sign(infos, "0.4.0.127.0.7.3.2.1");
    }

    Bytes sign(const Bytes &content, const char *content_type) const
    {
        std::shared_ptr<BIO> bio(BIO_new_mem_buf(content.data(), static_cast<int>(content.size())),
                                 BIO_free);
        const unsigned flags = CMS_BINARY | CMS_NOSMIMECAP | CMS_PARTIAL;
        std::shared_ptr<CMS_ContentInfo> cms(
            CMS_sign(nullptr, nullptr, nullptr, bio.get(), flags), CMS_ContentInfo_free);
        std::shared_ptr<ASN1_OBJECT> type(OBJ_txt2obj(content_type, 1), ASN1_OBJECT_free);
        check(cms && CMS_set1_eContentType(cms.get(), type.get()) == 1 &&
              CMS_add1_signer(cms.get(), ds.get(), ds_key.get(), EVP_sha256(), flags) &&
              CMS_final(cms.get(), bio.get(), nullptr, flags) == 1);
        return der(cms.get(), i2d_CMS_ContentInfo);
    }
};

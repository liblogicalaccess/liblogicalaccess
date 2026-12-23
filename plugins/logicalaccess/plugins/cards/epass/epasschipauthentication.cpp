#include <logicalaccess/plugins/cards/epass/epasschipauthentication.hpp>
#include <logicalaccess/plugins/cards/epass/epasscrypto.hpp>
#include <logicalaccess/plugins/cards/epass/epasspace.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>
#include <vector>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/dh.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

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

using PKeyPtr    = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY, EVP_PKEY_free>>;
using KeyCtxPtr = std::unique_ptr<EVP_PKEY_CTX, Deleter<EVP_PKEY_CTX, EVP_PKEY_CTX_free>>;
using MdCtxPtr  = std::unique_ptr<EVP_MD_CTX, Deleter<EVP_MD_CTX, EVP_MD_CTX_free>>;
using BnPtr     = std::unique_ptr<BIGNUM, Deleter<BIGNUM, BN_free>>;
using SigPtr    = std::unique_ptr<ECDSA_SIG, Deleter<ECDSA_SIG, ECDSA_SIG_free>>;

// id-PK: 0.4.0.127.0.7.2.2.1, followed by 1 for DH and 2 for ECDH.
const ByteVector ID_PK = {0x04, 0x00, 0x7F, 0x00, 0x07, 0x02, 0x02, 0x01};
// id-CA: 0.4.0.127.0.7.2.2.3, followed by the same, and by the cipher.
const ByteVector ID_CA = {0x04, 0x00, 0x7F, 0x00, 0x07, 0x02, 0x02, 0x03};
// standardizedDomainParameters: 0.4.0.127.0.7.1.2
const ByteVector ID_STANDARDIZED = {0x04, 0x00, 0x7F, 0x00, 0x07, 0x01, 0x02};

void check(bool ok, const char *message)
{
    if (!ok)
        ERR_clear_error();
    EXCEPTION_ASSERT_WITH_LOG(ok, LibLogicalAccessException, message);
}

bool has_prefix(const ByteVector &oid, const ByteVector &prefix, size_t extra)
{
    return oid.size() == prefix.size() + extra &&
           std::equal(prefix.begin(), prefix.end(), oid.begin());
}

ByteVector encode(uint8_t tag, const ByteVector &value)
{
    TLV tlv(tag);
    tlv.value(value);
    return tlv.compute_der();
}

ByteVector encode_oid(int nid)
{
    const ASN1_OBJECT *object = OBJ_nid2obj(nid);
    const unsigned char *data = OBJ_get0_data(object);
    return encode(0x06, ByteVector(data, data + OBJ_length(object)));
}

/**
 * OpenSSL does not know the references to the standardized domain parameters: replace them
 * by the name of the curve.
 */
ByteVector resolve_domain_parameters(const ByteVector &public_key)
{
    const auto root = TLV::parse_tlvs_der(public_key, true);
    check(root.size() == 1 && root[0]->tag() == 0x30, "Invalid public key.");
    const auto fields = TLV::parse_tlvs_der(root[0]->value(), true);
    check(fields.size() == 2 && fields[0]->tag() == 0x30, "Invalid public key.");
    const auto algorithm = TLV::parse_tlvs_der(fields[0]->value(), true);
    if (algorithm.size() != 2 || algorithm[0]->value() != ID_STANDARDIZED ||
        algorithm[1]->tag() != 0x02 || algorithm[1]->value().size() != 1)
        return public_key;

    const int curve = EPassPACE::get_curve_nid(algorithm[1]->value()[0]);
    if (curve == NID_undef)
        return public_key;
    auto parameters  = encode_oid(NID_X9_62_id_ecPublicKey);
    const auto name  = encode_oid(curve);
    parameters.insert(parameters.end(), name.begin(), name.end());
    auto content    = encode(0x30, parameters);
    const auto bits = fields[1]->compute_der();
    content.insert(content.end(), bits.begin(), bits.end());
    return encode(0x30, content);
}

PKeyPtr load_public_key(const ByteVector &data)
{
    const auto encoded       = resolve_domain_parameters(data);
    const unsigned char *ptr = encoded.data();
    PKeyPtr key(d2i_PUBKEY(nullptr, &ptr, static_cast<long>(encoded.size())));
    ERR_clear_error();
    return key;
}

struct Protocol
{
    ByteVector oid;
    ByteVector key_id;
};

struct PublicKey
{
    uint8_t type;
    ByteVector key_id;
    ByteVector data;
};
}

struct EPassChipAuthentication::Impl
{
    ByteVector oid;
    ByteVector key_id;
    ByteVector ephemeral_key;
    std::string cipher;
    ByteVector ks_enc;
    ByteVector ks_mac;

    ~Impl()
    {
        security::secureZeroBuffer(ks_enc);
        security::secureZeroBuffer(ks_mac);
    }

    void agree(EVP_PKEY *chip_key, bool ecdh)
    {
        KeyCtxPtr ctx(EVP_PKEY_CTX_new_from_pkey(nullptr, chip_key, nullptr));
        EVP_PKEY *generated = nullptr;
        check(ctx && EVP_PKEY_keygen_init(ctx.get()) == 1 &&
                  EVP_PKEY_keygen(ctx.get(), &generated) == 1,
              "Cannot generate the Chip Authentication key.");
        const PKeyPtr key(generated);
        if (ecdh)
            check(EVP_PKEY_set_utf8_string_param(
                      key.get(), OSSL_PKEY_PARAM_EC_POINT_CONVERSION_FORMAT,
                      OSSL_PKEY_EC_POINT_CONVERSION_FORMAT_UNCOMPRESSED) == 1,
                  "Cannot set the encoding of the Chip Authentication key.");

        unsigned char *encoded = nullptr;
        const size_t length    = EVP_PKEY_get1_encoded_public_key(key.get(), &encoded);
        check(length > 0, "Cannot encode the Chip Authentication key.");
        ephemeral_key.assign(encoded, encoded + length);
        OPENSSL_free(encoded);
        // A DH key is an unsigned integer, without leading zero.
        if (!ecdh)
            ephemeral_key.erase(ephemeral_key.begin(),
                                std::find_if(ephemeral_key.begin(), ephemeral_key.end(),
                                             [](uint8_t byte) { return byte != 0; }));

        ctx.reset(EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr));
        size_t size = 0;
        check(ctx && EVP_PKEY_derive_init(ctx.get()) == 1 &&
                  (ecdh || EVP_PKEY_CTX_set_dh_pad(ctx.get(), 1) == 1) &&
                  EVP_PKEY_derive_set_peer(ctx.get(), chip_key) == 1 &&
                  EVP_PKEY_derive(ctx.get(), nullptr, &size) == 1,
              "The Chip Authentication key of the chip is invalid.");
        ByteVector secret(size);
        security::SecureZeroGuard guard({&secret});
        check(EVP_PKEY_derive(ctx.get(), secret.data(), &size) == 1 &&
                  size == secret.size(),
              "Chip Authentication key agreement failed.");

        // The last byte of the protocol is 1 for 3DES, then 2 to 4 for the AES key sizes.
        const uint8_t strength  = oid.back();
        const size_t key_length = strength == 1 ? 16 : 8 * strength;
        cipher                  = strength == 1 ? "3des" : "aes";
        ks_enc = EPassCrypto::derive_key(secret, 1, cipher, key_length);
        ks_mac = EPassCrypto::derive_key(secret, 2, cipher, key_length);
    }
};

EPassChipAuthentication::EPassChipAuthentication()
    : impl_(new Impl)
{
}

EPassChipAuthentication::~EPassChipAuthentication() = default;

std::unique_ptr<EPassChipAuthentication>
EPassChipAuthentication::create(const ByteVector &dg14)
{
    const auto file = TLV::parse_tlvs_der(dg14, true);
    check(file.size() == 1 && file[0]->tag() == 0x6E, "Invalid EF.DG14 file.");
    const auto set = TLV::parse_tlvs_der(file[0]->value(), true);
    check(set.size() == 1 && set[0]->tag() == 0x31, "Invalid EF.DG14 file.");

    std::vector<Protocol> protocols;
    std::vector<PublicKey> keys;
    for (const auto &entry : TLV::parse_tlvs_der(set[0]->value(), true))
    {
        const auto fields = TLV::parse_tlvs_der(entry->value(), true);
        if (fields.size() < 2 || fields[0]->tag() != 0x06)
            continue;
        const auto oid = fields[0]->value();
        const auto key_id =
            fields.size() > 2 && fields[2]->tag() == 0x02 ? fields[2]->value() : ByteVector();
        if (has_prefix(oid, ID_CA, 2) && oid.back() >= 1 && oid.back() <= 4 &&
            fields[1]->tag() == 0x02 && fields[1]->value() == ByteVector{1})
            protocols.push_back({oid, key_id});
        else if (has_prefix(oid, ID_PK, 1) && fields[1]->tag() == 0x30)
            keys.push_back({oid.back(), key_id, fields[1]->compute_der()});
    }

    // The strongest cipher first, and ECDH is preferred to DH.
    std::stable_sort(protocols.begin(), protocols.end(),
                     [](const Protocol &a, const Protocol &b) {
                         return std::make_pair(a.oid[9], a.oid[8]) >
                                std::make_pair(b.oid[9], b.oid[8]);
                     });
    for (const auto &protocol : protocols)
    {
        const uint8_t type = protocol.oid[8];
        for (const auto &key : keys)
        {
            if (key.type != type || key.key_id != protocol.key_id)
                continue;
            const auto chip_key = load_public_key(key.data);
            const int id        = chip_key ? EVP_PKEY_get_base_id(chip_key.get()) : 0;
            const bool ecdh     = type == 2 && id == EVP_PKEY_EC;
            if (!ecdh && !(type == 1 && (id == EVP_PKEY_DH || id == EVP_PKEY_DHX)))
            {
                LOG(WARNINGS) << "Unsupported Chip Authentication public key.";
                continue;
            }
            std::unique_ptr<EPassChipAuthentication> result(new EPassChipAuthentication);
            result->impl_->oid    = protocol.oid;
            result->impl_->key_id = protocol.key_id;
            result->impl_->agree(chip_key.get(), ecdh);
            return result;
        }
    }
    return nullptr;
}

ByteVector EPassChipAuthentication::get_oid() const
{
    return impl_->oid;
}

ByteVector EPassChipAuthentication::get_key_id() const
{
    return impl_->key_id;
}

ByteVector EPassChipAuthentication::get_ephemeral_key() const
{
    return impl_->ephemeral_key;
}

std::string EPassChipAuthentication::get_cipher() const
{
    return impl_->cipher;
}

ByteVector EPassChipAuthentication::get_session_enc_key() const
{
    return impl_->ks_enc;
}

ByteVector EPassChipAuthentication::get_session_mac_key() const
{
    return impl_->ks_mac;
}

struct EPassActiveAuthentication::Impl
{
    PKeyPtr key;
    bool rsa = false;

    /**
     * ISO/IEC 9796-2 digital signature scheme 1, with partial recovery: the signature
     * contains 6A || M1 || H(M1 || challenge) || trailer.
     */
    bool verify_rsa(const ByteVector &challenge, const ByteVector &signature) const
    {
        KeyCtxPtr ctx(EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr));
        ByteVector message(signature.size());
        size_t size = message.size();
        // The raw public key operation.
        if (!ctx || EVP_PKEY_encrypt_init(ctx.get()) != 1 ||
            EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_NO_PADDING) != 1 ||
            EVP_PKEY_encrypt(ctx.get(), message.data(), &size, signature.data(),
                             signature.size()) != 1 ||
            size != message.size())
            return false;

        // The signature is allowed to be the smallest of s and n - s.
        if ((message.back() & 0x0F) != 0x0C)
        {
            BIGNUM *modulus = nullptr;
            EVP_PKEY_get_bn_param(key.get(), OSSL_PKEY_PARAM_RSA_N, &modulus);
            const BnPtr n(modulus);
            const BnPtr m(BN_bin2bn(message.data(), static_cast<int>(message.size()), nullptr));
            if (!n || !m || BN_sub(m.get(), n.get(), m.get()) != 1 ||
                BN_bn2binpad(m.get(), message.data(), static_cast<int>(message.size())) !=
                    static_cast<int>(message.size()))
                return false;
        }

        const EVP_MD *digest = nullptr;
        size_t trailer       = 2;
        if (message.back() == 0xBC)
        {
            digest  = EVP_sha1();
            trailer = 1;
        }
        else if (message.back() == 0xCC)
        {
            switch (message[message.size() - 2])
            {
            case 0x38: digest = EVP_sha224(); break;
            case 0x34: digest = EVP_sha256(); break;
            case 0x36: digest = EVP_sha384(); break;
            case 0x35: digest = EVP_sha512(); break;
            default: return false;
            }
        }
        else
            return false;

        const size_t hash_size = EVP_MD_get_size(digest);
        if (message[0] != 0x6A || message.size() <= 1 + hash_size + trailer)
            return false;
        const auto hash = message.end() - trailer - hash_size;
        ByteVector data(message.begin() + 1, hash);
        data.insert(data.end(), challenge.begin(), challenge.end());
        ByteVector expected(hash_size);
        return EVP_Digest(data.data(), data.size(), expected.data(), nullptr, digest,
                          nullptr) == 1 &&
               std::equal(expected.begin(), expected.end(), hash);
    }

    /**
     * Plain signature format: r || s.
     */
    bool verify_ecdsa(const ByteVector &challenge, const ByteVector &signature) const
    {
        const int half = static_cast<int>(signature.size() / 2);
        SigPtr sig(ECDSA_SIG_new());
        BnPtr r(BN_bin2bn(signature.data(), half, nullptr));
        BnPtr s(BN_bin2bn(signature.data() + half, half, nullptr));
        if (!sig || !r || !s || ECDSA_SIG_set0(sig.get(), r.get(), s.get()) != 1)
            return false;
        r.release();
        s.release();
        unsigned char *encoded = nullptr;
        const int size         = i2d_ECDSA_SIG(sig.get(), &encoded);
        if (size <= 0)
            return false;
        const ByteVector der(encoded, encoded + size);
        OPENSSL_free(encoded);

        // EF.DG14 should announce the hash algorithm, but it is missing from some
        // documents. A valid signature is a proof with any of the allowed ones.
        for (const auto digest : {EVP_sha256(), EVP_sha384(), EVP_sha512(), EVP_sha224()})
        {
            MdCtxPtr ctx(EVP_MD_CTX_new());
            if (ctx &&
                EVP_DigestVerifyInit(ctx.get(), nullptr, digest, nullptr, key.get()) == 1 &&
                EVP_DigestVerify(ctx.get(), der.data(), der.size(), challenge.data(),
                                 challenge.size()) == 1)
                return true;
        }
        return false;
    }
};

EPassActiveAuthentication::EPassActiveAuthentication()
    : impl_(new Impl)
{
}

EPassActiveAuthentication::~EPassActiveAuthentication() = default;

std::unique_ptr<EPassActiveAuthentication>
EPassActiveAuthentication::create(const ByteVector &dg15)
{
    const auto file = TLV::parse_tlvs_der(dg15, true);
    check(file.size() == 1 && file[0]->tag() == 0x6F, "Invalid EF.DG15 file.");
    auto key     = load_public_key(file[0]->value());
    const int id = key ? EVP_PKEY_get_base_id(key.get()) : 0;
    if (id != EVP_PKEY_RSA && id != EVP_PKEY_EC)
    {
        LOG(WARNINGS) << "Unsupported Active Authentication public key.";
        return nullptr;
    }
    std::unique_ptr<EPassActiveAuthentication> result(new EPassActiveAuthentication);
    result->impl_->rsa = id == EVP_PKEY_RSA;
    result->impl_->key = std::move(key);
    return result;
}

size_t EPassActiveAuthentication::get_signature_size() const
{
    if (impl_->rsa)
        return EVP_PKEY_get_size(impl_->key.get());
    // Twice the size of the order of the curve.
    BIGNUM *order = nullptr;
    EVP_PKEY_get_bn_param(impl_->key.get(), OSSL_PKEY_PARAM_EC_ORDER, &order);
    const BnPtr guard(order);
    check(order != nullptr, "Invalid Active Authentication public key.");
    return 2 * BN_num_bytes(order);
}

bool EPassActiveAuthentication::verify(const ByteVector &challenge,
                                       const ByteVector &signature) const
{
    const bool valid = signature.size() == get_signature_size() &&
                       (impl_->rsa ? impl_->verify_rsa(challenge, signature)
                                   : impl_->verify_ecdsa(challenge, signature));
    ERR_clear_error();
    return valid;
}

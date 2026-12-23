#include <logicalaccess/plugins/cards/epass/epasspace.hpp>
#include <logicalaccess/plugins/cards/epass/epasscrypto.hpp>
#include <logicalaccess/plugins/cards/epass/utils.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>

#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/obj_mac.h>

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

using BnPtr    = std::unique_ptr<BIGNUM, Deleter<BIGNUM, BN_clear_free>>;
using BnCtxPtr = std::unique_ptr<BN_CTX, Deleter<BN_CTX, BN_CTX_free>>;
using GroupPtr = std::unique_ptr<EC_GROUP, Deleter<EC_GROUP, EC_GROUP_free>>;
using PointPtr = std::unique_ptr<EC_POINT, Deleter<EC_POINT, EC_POINT_clear_free>>;

// id-PACE: 0.4.0.127.0.7.2.2.4
const ByteVector ID_PACE = {0x04, 0x00, 0x7F, 0x00, 0x07, 0x02, 0x02, 0x04};
const uint8_t MAPPING_ECDH_GM = 2;

void check(bool ok, const char *message)
{
    EXCEPTION_ASSERT_WITH_LOG(ok, LibLogicalAccessException, message);
}

/**
 * Standardized domain parameters: ICAO Doc 9303-11, table 12.
 */
int curve_nid(int parameter_id)
{
    switch (parameter_id)
    {
    case 8: return NID_X9_62_prime192v1;
    case 9: return NID_brainpoolP192r1;
    case 10: return NID_secp224r1;
    case 11: return NID_brainpoolP224r1;
    case 12: return NID_X9_62_prime256v1;
    case 13: return NID_brainpoolP256r1;
    case 14: return NID_brainpoolP320r1;
    case 15: return NID_secp384r1;
    case 16: return NID_brainpoolP384r1;
    case 17: return NID_brainpoolP512r1;
    case 18: return NID_secp521r1;
    default: return NID_undef;
    }
}

GroupPtr create_group(int parameter_id)
{
    const int nid = curve_nid(parameter_id);
    return GroupPtr(nid == NID_undef ? nullptr : EC_GROUP_new_by_curve_name(nid));
}
}

struct EPassPACE::Impl
{
    ByteVector oid;
    std::string cipher_name;
    size_t key_length = 0;
    std::shared_ptr<openssl::SymmetricCipher> cipher;

    BnCtxPtr ctx;
    GroupPtr group;
    size_t field_size = 0;

    ByteVector password_key;
    ByteVector nonce;
    BnPtr mapping_key;
    PointPtr generator; // The mapped generator.
    BnPtr ephemeral_key;
    ByteVector public_key;
    ByteVector chip_public_key;
    ByteVector ks_enc;
    ByteVector ks_mac;

    ~Impl()
    {
        for (auto buffer : {&password_key, &nonce, &ks_enc, &ks_mac})
            security::secureZeroBuffer(*buffer);
    }

    PointPtr new_point() const
    {
        PointPtr point(EC_POINT_new(group.get()));
        check(point != nullptr, "Cannot allocate an elliptic curve point.");
        return point;
    }

    BnPtr private_key(const ByteVector &data) const
    {
        BnPtr key(BN_secure_new());
        check(key != nullptr, "Cannot allocate a PACE private key.");
        const BIGNUM *order = EC_GROUP_get0_order(group.get());
        if (data.empty())
        {
            do
            {
                check(BN_priv_rand_range(key.get(), order) == 1,
                      "Cannot generate a PACE private key.");
            } while (BN_is_zero(key.get()));
        }
        else
        {
            check(BN_bin2bn(data.data(), static_cast<int>(data.size()), key.get()) !=
                      nullptr,
                  "Cannot import the PACE private key.");
            check(!BN_is_zero(key.get()) && BN_cmp(key.get(), order) < 0,
                  "Invalid PACE private key.");
        }
        BN_set_flags(key.get(), BN_FLG_CONSTTIME);
        return key;
    }

    /**
     * Decode a public key. OpenSSL checks that the point is on the curve, and all the
     * standardized curves have a cofactor of 1.
     */
    PointPtr decode_point(const ByteVector &data) const
    {
        check(data.size() == 1 + 2 * field_size && data[0] == POINT_CONVERSION_UNCOMPRESSED,
              "Invalid PACE public key encoding.");
        auto point = new_point();
        check(EC_POINT_oct2point(group.get(), point.get(), data.data(), data.size(),
                                 ctx.get()) == 1,
              "The PACE public key is not on the curve.");
        return point;
    }

    ByteVector encode_point(const EC_POINT *point) const
    {
        ByteVector data(1 + 2 * field_size);
        check(EC_POINT_point2oct(group.get(), point, POINT_CONVERSION_UNCOMPRESSED,
                                 data.data(), data.size(), ctx.get()) == data.size(),
              "Cannot encode the PACE public key.");
        return data;
    }

    /**
     * Compute key * point. The result cannot be the point at infinity.
     */
    PointPtr multiply(const EC_POINT *point, const BIGNUM *key) const
    {
        auto result = new_point();
        check(EC_POINT_mul(group.get(), result.get(), nullptr, point, key, ctx.get()) == 1 &&
                  !EC_POINT_is_at_infinity(group.get(), result.get()),
              "PACE elliptic curve computation failed.");
        return result;
    }

    /**
     * Compute the authentication token over the public key of the other party.
     */
    ByteVector token(const ByteVector &peer_public_key) const
    {
        check(!ks_mac.empty(), "The PACE key agreement has not been performed.");

        TLV oid_tlv(0x06);
        oid_tlv.value(oid);
        TLV point_tlv(0x86);
        point_tlv.value(peer_public_key);
        auto content     = oid_tlv.compute_der();
        const auto point = point_tlv.compute_der();
        content.insert(content.end(), point.begin(), point.end());

        // The tag is 7F49, while the TLV class only handles single byte tags.
        TLV public_key_tlv(0x49);
        public_key_tlv.value(content);
        auto data = public_key_tlv.compute_der();
        data.insert(data.begin(), 0x7F);

        // CMAC does its own padding, contrary to the retail MAC.
        if (cipher_name == "3des")
            data = ISO24727Crypto::pad(data, cipher->getBlockSize());
        return EPassCrypto().compute_mac(cipher, data, ks_mac);
    }
};

std::vector<EPassPACEInfo> EPassPACE::parse_card_access(const ByteVector &raw)
{
    std::vector<EPassPACEInfo> infos;

    const auto root = TLV::parse_tlvs_der(raw, true);
    check(root.size() == 1 && root[0]->tag() == 0x31, "Cannot parse EF.CardAccess.");
    for (const auto &entry : TLV::parse_tlvs_der(root[0]->value(), true))
    {
        if (entry->tag() != 0x30)
            continue;
        const auto fields = TLV::parse_tlvs_der(entry->value(), true);
        if (fields.size() < 2 || fields[0]->tag() != 0x06 || fields[1]->tag() != 0x02)
            continue;

        // The OID of a PACEInfo has two more components: the mapping and the cipher.
        // PACEDomainParameterInfo only has one, and other protocols are ignored.
        EPassPACEInfo info;
        info.oid_ = fields[0]->value();
        if (info.oid_.size() != ID_PACE.size() + 2 ||
            !std::equal(ID_PACE.begin(), ID_PACE.end(), info.oid_.begin()))
            continue;
        const auto version = fields[1]->value();
        if (version.size() != 1)
            continue;
        info.version_ = version[0];
        if (fields.size() > 2 && fields[2]->tag() == 0x02)
        {
            const auto id = fields[2]->value();
            if (id.size() == 1 && id[0] < 0x80)
                info.parameter_id_ = id[0];
        }
        infos.push_back(info);
    }
    return infos;
}

bool EPassPACE::is_supported(const EPassPACEInfo &info)
{
    return info.version_ == 2 && info.oid_.size() == ID_PACE.size() + 2 &&
           std::equal(ID_PACE.begin(), ID_PACE.end(), info.oid_.begin()) &&
           info.oid_[8] == MAPPING_ECDH_GM && info.oid_[9] >= 1 && info.oid_[9] <= 4 &&
           create_group(info.parameter_id_) != nullptr;
}

std::shared_ptr<EPassPACEInfo>
EPassPACE::select_info(const std::vector<EPassPACEInfo> &infos)
{
    std::shared_ptr<EPassPACEInfo> best;
    for (const auto &info : infos)
    {
        // The last byte is ordered by strength: 3DES, AES-128, AES-192 and AES-256.
        if (is_supported(info) && (!best || info.oid_.back() > best->oid_.back()))
            best = std::make_shared<EPassPACEInfo>(info);
    }
    return best;
}

ByteVector EPassPACE::encode_mrz(const std::string &mrz)
{
    const auto information = EPassUtils::mrz_information(mrz);
    return openssl::SHA1Hash(ByteVector(information.begin(), information.end()));
}

ByteVector EPassPACE::encode_can(const std::string &can)
{
    return ByteVector(can.begin(), can.end());
}

EPassPACE::EPassPACE(const EPassPACEInfo &info, const ByteVector &password)
    : impl_(new Impl)
{
    check(is_supported(info), "Unsupported PACE parameters.");
    check(!password.empty(), "The PACE password is empty.");

    impl_->oid = info.oid_;
    if (info.oid_.back() == 1)
    {
        impl_->cipher_name = "3des";
        impl_->key_length  = 16;
        impl_->cipher      = std::make_shared<openssl::DESCipher>();
    }
    else
    {
        impl_->cipher_name = "aes";
        impl_->key_length  = 8 * info.oid_.back();
        impl_->cipher      = std::make_shared<openssl::AESCipher>();
    }

    impl_->ctx.reset(BN_CTX_secure_new());
    impl_->group = create_group(info.parameter_id_);
    check(impl_->ctx && impl_->group, "Cannot initialize the PACE domain parameters.");
    impl_->field_size = (EC_GROUP_get_degree(impl_->group.get()) + 7) / 8;
    impl_->password_key =
        EPassCrypto::derive_key(password, 3, impl_->cipher_name, impl_->key_length);
}

EPassPACE::~EPassPACE() = default;

void EPassPACE::set_encrypted_nonce(const ByteVector &encrypted_nonce)
{
    check(!encrypted_nonce.empty() &&
              encrypted_nonce.size() % impl_->cipher->getBlockSize() == 0,
          "Invalid PACE nonce length.");
    impl_->cipher->decipher(encrypted_nonce, impl_->nonce, impl_->password_key);
}

ByteVector EPassPACE::generate_mapping_key(const ByteVector &private_key)
{
    impl_->mapping_key = impl_->private_key(private_key);
    impl_->public_key  = impl_->encode_point(
        impl_->multiply(EC_GROUP_get0_generator(impl_->group.get()),
                        impl_->mapping_key.get())
            .get());
    return impl_->public_key;
}

void EPassPACE::map_nonce(const ByteVector &chip_public_key)
{
    check(!impl_->nonce.empty() && impl_->mapping_key, "Unexpected PACE step.");
    check(chip_public_key != impl_->public_key, "The PACE public keys must differ.");

    // G' = s * G + H
    const auto H =
        impl_->multiply(impl_->decode_point(chip_public_key).get(), impl_->mapping_key.get());
    BnPtr s(BN_secure_new());
    check(s && BN_bin2bn(impl_->nonce.data(), static_cast<int>(impl_->nonce.size()),
                         s.get()) != nullptr,
          "Cannot import the PACE nonce.");
    auto generator = impl_->new_point();
    check(EC_POINT_mul(impl_->group.get(), generator.get(), s.get(), nullptr, nullptr,
                       impl_->ctx.get()) == 1 &&
              EC_POINT_add(impl_->group.get(), generator.get(), generator.get(), H.get(),
                           impl_->ctx.get()) == 1 &&
              !EC_POINT_is_at_infinity(impl_->group.get(), generator.get()),
          "PACE nonce mapping failed.");
    impl_->generator = std::move(generator);
    impl_->mapping_key.reset();
}

ByteVector EPassPACE::generate_ephemeral_key(const ByteVector &private_key)
{
    check(impl_->generator != nullptr, "Unexpected PACE step.");
    impl_->ephemeral_key = impl_->private_key(private_key);
    impl_->public_key    = impl_->encode_point(
        impl_->multiply(impl_->generator.get(), impl_->ephemeral_key.get()).get());
    return impl_->public_key;
}

void EPassPACE::agree(const ByteVector &chip_public_key)
{
    check(impl_->ephemeral_key != nullptr, "Unexpected PACE step.");
    check(chip_public_key != impl_->public_key, "The PACE public keys must differ.");

    const auto shared = impl_->multiply(impl_->decode_point(chip_public_key).get(),
                                        impl_->ephemeral_key.get());
    BnPtr x(BN_secure_new());
    ByteVector secret(impl_->field_size);
    security::SecureZeroGuard guard({&secret});
    check(x && EC_POINT_get_affine_coordinates(impl_->group.get(), shared.get(), x.get(),
                                               nullptr, impl_->ctx.get()) == 1 &&
              BN_bn2binpad(x.get(), secret.data(), static_cast<int>(secret.size())) ==
                  static_cast<int>(secret.size()),
          "PACE key agreement failed.");

    impl_->chip_public_key = chip_public_key;
    impl_->ks_enc =
        EPassCrypto::derive_key(secret, 1, impl_->cipher_name, impl_->key_length);
    impl_->ks_mac =
        EPassCrypto::derive_key(secret, 2, impl_->cipher_name, impl_->key_length);
    impl_->ephemeral_key.reset();
}

ByteVector EPassPACE::get_token() const
{
    return impl_->token(impl_->chip_public_key);
}

bool EPassPACE::verify_token(const ByteVector &chip_token) const
{
    const auto expected = impl_->token(impl_->public_key);
    return chip_token.size() == expected.size() &&
           CRYPTO_memcmp(chip_token.data(), expected.data(), expected.size()) == 0;
}

std::string EPassPACE::get_cipher() const
{
    return impl_->cipher_name;
}

ByteVector EPassPACE::get_session_enc_key() const
{
    return impl_->ks_enc;
}

ByteVector EPassPACE::get_session_mac_key() const
{
    return impl_->ks_mac;
}

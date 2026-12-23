#include <logicalaccess/plugins/cards/epass/epasspace.hpp>
#include <logicalaccess/plugins/cards/epass/epasscrypto.hpp>
#include <logicalaccess/plugins/cards/epass/utils.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/dh.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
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

using BnPtr     = std::unique_ptr<BIGNUM, Deleter<BIGNUM, BN_clear_free>>;
using BnCtxPtr  = std::unique_ptr<BN_CTX, Deleter<BN_CTX, BN_CTX_free>>;
using GroupPtr  = std::unique_ptr<EC_GROUP, Deleter<EC_GROUP, EC_GROUP_free>>;
using PointPtr  = std::unique_ptr<EC_POINT, Deleter<EC_POINT, EC_POINT_clear_free>>;
using PKeyPtr   = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY, EVP_PKEY_free>>;
using KeyCtxPtr = std::unique_ptr<EVP_PKEY_CTX, Deleter<EVP_PKEY_CTX, EVP_PKEY_CTX_free>>;

// id-PACE: 0.4.0.127.0.7.2.2.4, followed by the mapping and by the cipher.
const ByteVector ID_PACE = {0x04, 0x00, 0x7F, 0x00, 0x07, 0x02, 0x02, 0x04};
enum Mapping : uint8_t
{
    DH_GM    = 1,
    ECDH_GM  = 2,
    DH_IM    = 3,
    ECDH_IM  = 4,
    ECDH_CAM = 6
};

bool is_dh(uint8_t mapping)
{
    return mapping == DH_GM || mapping == DH_IM;
}

bool is_integrated(uint8_t mapping)
{
    return mapping == DH_IM || mapping == ECDH_IM;
}

void check(bool ok, const char *message)
{
    if (!ok)
        ERR_clear_error();
    EXCEPTION_ASSERT_WITH_LOG(ok, LibLogicalAccessException, message);
}

BnPtr new_bn()
{
    BnPtr bn(BN_secure_new());
    check(bn != nullptr, "Cannot allocate a PACE number.");
    return bn;
}

BnPtr import_bn(const ByteVector &data)
{
    auto bn = new_bn();
    check(BN_bin2bn(data.data(), static_cast<int>(data.size()), bn.get()) != nullptr,
          "Cannot import a PACE number.");
    BN_set_flags(bn.get(), BN_FLG_CONSTTIME);
    return bn;
}

ByteVector export_bn(const BIGNUM *bn, size_t size)
{
    ByteVector data(size);
    check(BN_bn2binpad(bn, data.data(), static_cast<int>(size)) == static_cast<int>(size),
          "Cannot export a PACE number.");
    return data;
}

/**
 * The group of a Diffie-Hellman key agreement, whose elements are handled in their encoded
 * form. The operations refuse the neutral element, both as an input and as a result.
 */
class Group
{
  public:
    Group()
        : ctx_(BN_CTX_secure_new())
    {
        check(ctx_ != nullptr, "Cannot initialize the PACE domain parameters.");
    }
    virtual ~Group() = default;

    virtual const BIGNUM *order() const       = 0;
    virtual const BIGNUM *prime() const       = 0;
    virtual ByteVector generator() const      = 0;
    virtual ByteVector power(const ByteVector &element, const BIGNUM *exponent) const = 0;
    virtual ByteVector combine(const ByteVector &a, const ByteVector &b) const        = 0;

    /**
     * Check a public key, and return its canonical encoding.
     */
    virtual ByteVector validate(const ByteVector &element) const = 0;

    /**
     * Get the shared secret that corresponds to an element.
     */
    virtual ByteVector secret(const ByteVector &element) const = 0;

    /**
     * Map a number to an element (ICAO Doc 9303-11, 4.4.3.3.2).
     */
    virtual ByteVector map(const BIGNUM *number) const = 0;
    virtual bool can_map() const                       = 0;

    /**
     * The tag of the elements in the public key data objects.
     */
    virtual uint8_t tag() const = 0;

  protected:
    BnCtxPtr ctx_;
};

class CurveGroup : public Group
{
  public:
    explicit CurveGroup(int nid)
        : group_(EC_GROUP_new_by_curve_name(nid))
        , p_(new_bn())
        , a_(new_bn())
        , b_(new_bn())
    {
        check(group_ && EC_GROUP_get_curve(group_.get(), p_.get(), a_.get(), b_.get(),
                                           ctx_.get()) == 1,
              "Cannot initialize the PACE domain parameters.");
        size_ = (EC_GROUP_get_degree(group_.get()) + 7) / 8;
    }

    const BIGNUM *order() const override { return EC_GROUP_get0_order(group_.get()); }
    const BIGNUM *prime() const override { return p_.get(); }
    uint8_t tag() const override { return 0x86; }

    ByteVector generator() const override
    {
        return encode(EC_GROUP_get0_generator(group_.get()));
    }

    ByteVector power(const ByteVector &element, const BIGNUM *exponent) const override
    {
        const auto point = decode(element);
        const auto result = new_point();
        check(EC_POINT_mul(group_.get(), result.get(), nullptr, point.get(), exponent,
                           ctx_.get()) == 1,
              "PACE elliptic curve computation failed.");
        return encode(result.get());
    }

    ByteVector combine(const ByteVector &a, const ByteVector &b) const override
    {
        const auto result = new_point();
        check(EC_POINT_add(group_.get(), result.get(), decode(a).get(), decode(b).get(),
                           ctx_.get()) == 1,
              "PACE elliptic curve computation failed.");
        return encode(result.get());
    }

    ByteVector validate(const ByteVector &element) const override
    {
        return encode(decode(element).get());
    }

    // The abscissa.
    ByteVector secret(const ByteVector &element) const override
    {
        return ByteVector(element.begin() + 1, element.begin() + 1 + size_);
    }

    bool can_map() const override { return BN_mod_word(p_.get(), 4) == 3; }

    // ICAO Doc 9303-11, appendix B.2, with the same names. All the standardized curves
    // have a cofactor of 1.
    ByteVector map(const BIGNUM *number) const override
    {
        BN_CTX *ctx     = ctx_.get();
        const BIGNUM *p = p_.get();
        auto alpha = new_bn(), x2 = new_bn(), x3 = new_bn(), h2 = new_bn(), u = new_bn(),
             A = new_bn(), tmp = new_bn(), exponent = new_bn();

        // alpha = -t^2
        bool ok = BN_mod_sqr(alpha.get(), number, p, ctx) == 1 &&
                  BN_mod_sub(alpha.get(), p, alpha.get(), p, ctx) == 1;
        // X2 = -b * (1 + alpha + alpha^2) / (a * (alpha + alpha^2))
        ok = ok && BN_mod_sqr(tmp.get(), alpha.get(), p, ctx) == 1 &&
             BN_mod_add(tmp.get(), tmp.get(), alpha.get(), p, ctx) == 1 &&
             BN_mod_mul(x2.get(), tmp.get(), a_.get(), p, ctx) == 1 &&
             BN_mod_inverse(x2.get(), x2.get(), p, ctx) != nullptr &&
             BN_add_word(tmp.get(), 1) == 1 &&
             BN_mod_mul(x2.get(), x2.get(), tmp.get(), p, ctx) == 1 &&
             BN_mod_mul(x2.get(), x2.get(), b_.get(), p, ctx) == 1 &&
             BN_mod_sub(x2.get(), p, x2.get(), p, ctx) == 1;
        // X3 = alpha * X2
        ok = ok && BN_mod_mul(x3.get(), alpha.get(), x2.get(), p, ctx) == 1;
        // h2 = X2^3 + a * X2 + b
        ok = ok && BN_mod_sqr(h2.get(), x2.get(), p, ctx) == 1 &&
             BN_mod_add(h2.get(), h2.get(), a_.get(), p, ctx) == 1 &&
             BN_mod_mul(h2.get(), h2.get(), x2.get(), p, ctx) == 1 &&
             BN_mod_add(h2.get(), h2.get(), b_.get(), p, ctx) == 1;
        // U = t^3 * h2
        ok = ok && BN_mod_sqr(u.get(), number, p, ctx) == 1 &&
             BN_mod_mul(u.get(), u.get(), number, p, ctx) == 1 &&
             BN_mod_mul(u.get(), u.get(), h2.get(), p, ctx) == 1;
        // A = h2^(p - 1 - (p + 1) / 4)
        ok = ok && BN_copy(tmp.get(), p) != nullptr && BN_add_word(tmp.get(), 1) == 1 &&
             BN_rshift(tmp.get(), tmp.get(), 2) == 1 &&
             BN_sub(exponent.get(), p, tmp.get()) == 1 &&
             BN_sub_word(exponent.get(), 1) == 1 &&
             BN_mod_exp(A.get(), h2.get(), exponent.get(), p, ctx) == 1;
        // (X2, A * h2) if A^2 * h2 = 1, otherwise (X3, A * U)
        ok = ok && BN_mod_sqr(tmp.get(), A.get(), p, ctx) == 1 &&
             BN_mod_mul(tmp.get(), tmp.get(), h2.get(), p, ctx) == 1;
        const bool first = ok && BN_is_one(tmp.get());
        ok = ok && BN_mod_mul(tmp.get(), A.get(), first ? h2.get() : u.get(), p, ctx) == 1;

        // It checks that the point is on the curve.
        const auto point = new_point();
        check(ok && EC_POINT_set_affine_coordinates(group_.get(), point.get(),
                                                    first ? x2.get() : x3.get(), tmp.get(),
                                                    ctx) == 1,
              "PACE integrated mapping failed.");
        return encode(point.get());
    }

  private:
    PointPtr new_point() const
    {
        PointPtr point(EC_POINT_new(group_.get()));
        check(point != nullptr, "Cannot allocate an elliptic curve point.");
        return point;
    }

    // OpenSSL checks that the point is on the curve, and all the standardized curves have
    // a cofactor of 1.
    PointPtr decode(const ByteVector &data) const
    {
        check(data.size() == 1 + 2 * size_ && data[0] == POINT_CONVERSION_UNCOMPRESSED,
              "Invalid PACE public key encoding.");
        auto point = new_point();
        check(EC_POINT_oct2point(group_.get(), point.get(), data.data(), data.size(),
                                 ctx_.get()) == 1,
              "The PACE public key is not on the curve.");
        return point;
    }

    // It fails for the point at infinity, which has another length.
    ByteVector encode(const EC_POINT *point) const
    {
        ByteVector data(1 + 2 * size_);
        check(EC_POINT_point2oct(group_.get(), point, POINT_CONVERSION_UNCOMPRESSED,
                                 data.data(), data.size(), ctx_.get()) == data.size(),
              "Cannot encode the PACE public key.");
        return data;
    }

    GroupPtr group_;
    BnPtr p_;
    BnPtr a_;
    BnPtr b_;
    size_t size_ = 0;
};

class ModpGroup : public Group
{
  public:
    explicit ModpGroup(const char *name)
    {
        KeyCtxPtr ctx(EVP_PKEY_CTX_new_from_name(nullptr, "DHX", nullptr));
        EVP_PKEY *parameters = nullptr;
        check(ctx && EVP_PKEY_paramgen_init(ctx.get()) == 1 &&
                  EVP_PKEY_CTX_set_group_name(ctx.get(), name) == 1 &&
                  EVP_PKEY_paramgen(ctx.get(), &parameters) == 1,
              "Cannot initialize the PACE domain parameters.");
        const PKeyPtr guard(parameters);
        BIGNUM *p = nullptr, *q = nullptr, *g = nullptr;
        EVP_PKEY_get_bn_param(parameters, OSSL_PKEY_PARAM_FFC_P, &p);
        EVP_PKEY_get_bn_param(parameters, OSSL_PKEY_PARAM_FFC_Q, &q);
        EVP_PKEY_get_bn_param(parameters, OSSL_PKEY_PARAM_FFC_G, &g);
        p_.reset(p);
        q_.reset(q);
        g_.reset(g);
        check(p_ && q_ && g_, "Cannot initialize the PACE domain parameters.");
    }

    const BIGNUM *order() const override { return q_.get(); }
    const BIGNUM *prime() const override { return p_.get(); }
    uint8_t tag() const override { return 0x84; }
    ByteVector generator() const override { return encode(g_.get()); }

    ByteVector power(const ByteVector &element, const BIGNUM *exponent) const override
    {
        const auto result = new_bn();
        check(BN_mod_exp(result.get(), import_bn(element).get(), exponent, p_.get(),
                         ctx_.get()) == 1,
              "PACE modular computation failed.");
        return encode(result.get());
    }

    ByteVector combine(const ByteVector &a, const ByteVector &b) const override
    {
        const auto result = new_bn();
        check(BN_mod_mul(result.get(), import_bn(a).get(), import_bn(b).get(), p_.get(),
                         ctx_.get()) == 1,
              "PACE modular computation failed.");
        return encode(result.get());
    }

    // RFC 2631, 2.1.5: it prevents the small subgroup attacks.
    ByteVector validate(const ByteVector &element) const override
    {
        const auto number = import_bn(element);
        const auto limit  = new_bn();
        const auto one    = new_bn();
        check(BN_copy(limit.get(), p_.get()) != nullptr && BN_sub_word(limit.get(), 1) == 1 &&
                  !BN_is_zero(number.get()) && !BN_is_one(number.get()) &&
                  BN_cmp(number.get(), limit.get()) < 0 &&
                  BN_mod_exp(one.get(), number.get(), q_.get(), p_.get(), ctx_.get()) == 1 &&
                  BN_is_one(one.get()),
              "Invalid PACE public key.");
        return encode(number.get());
    }

    // Contrary to the public keys, it has the length of the prime.
    ByteVector secret(const ByteVector &element) const override
    {
        return export_bn(import_bn(element).get(), BN_num_bytes(p_.get()));
    }

    bool can_map() const override { return true; }

    ByteVector map(const BIGNUM *number) const override
    {
        // The exponent is the cofactor (p - 1) / q.
        const auto cofactor = new_bn();
        const auto result   = new_bn();
        check(BN_copy(cofactor.get(), p_.get()) != nullptr &&
                  BN_sub_word(cofactor.get(), 1) == 1 &&
                  BN_div(cofactor.get(), nullptr, cofactor.get(), q_.get(), ctx_.get()) == 1 &&
                  BN_mod_exp(result.get(), number, cofactor.get(), p_.get(), ctx_.get()) == 1,
              "PACE integrated mapping failed.");
        return encode(result.get());
    }

  private:
    // An unsigned integer, without leading zero.
    ByteVector encode(const BIGNUM *element) const
    {
        check(!BN_is_zero(element) && !BN_is_one(element),
              "The PACE computation gave an invalid result.");
        return export_bn(element, BN_num_bytes(element));
    }

    BnPtr p_;
    BnPtr q_;
    BnPtr g_;
};

/**
 * Standardized domain parameters: ICAO Doc 9303-11, table 12.
 */
std::unique_ptr<Group> create_group(uint8_t mapping, int parameter_id)
{
    if (is_dh(mapping))
    {
        static const char *const NAMES[] = {"dh_1024_160", "dh_2048_224", "dh_2048_256"};
        if (parameter_id < 0 || parameter_id > 2)
            return nullptr;
        return std::unique_ptr<Group>(new ModpGroup(NAMES[parameter_id]));
    }
    const int nid = EPassPACE::get_curve_nid(parameter_id);
    if (nid == NID_undef)
        return nullptr;
    std::unique_ptr<Group> group(new CurveGroup(nid));
    if (is_integrated(mapping) && !group->can_map())
        return nullptr;
    return group;
}
}

int EPassPACE::get_curve_nid(int parameter_id)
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

struct EPassPACE::Impl
{
    ByteVector oid;
    uint8_t mapping = 0;
    std::string cipher_name;
    size_t key_length = 0;
    std::shared_ptr<openssl::SymmetricCipher> cipher;
    std::unique_ptr<Group> group;

    ByteVector password_key;
    ByteVector nonce;
    ByteVector mapping_nonce; // Integrated mapping
    BnPtr mapping_key;        // Generic mapping
    ByteVector chip_mapping_key;
    ByteVector generator; // The mapped generator.
    BnPtr ephemeral_key;
    ByteVector public_key;
    ByteVector chip_public_key;
    ByteVector ks_enc;
    ByteVector ks_mac;
    ByteVector chip_data;

    ~Impl()
    {
        for (auto buffer : {&password_key, &nonce, &generator, &ks_enc, &ks_mac, &chip_data})
            security::secureZeroBuffer(*buffer);
    }

    BnPtr private_key(const ByteVector &data) const
    {
        const BIGNUM *order = group->order();
        if (!data.empty())
        {
            auto key = import_bn(data);
            check(!BN_is_zero(key.get()) && BN_cmp(key.get(), order) < 0,
                  "Invalid PACE private key.");
            return key;
        }
        auto key = new_bn();
        do
        {
            check(BN_priv_rand_range(key.get(), order) == 1,
                  "Cannot generate a PACE private key.");
        } while (BN_is_zero(key.get()));
        BN_set_flags(key.get(), BN_FLG_CONSTTIME);
        return key;
    }

    /**
     * The pseudo-random number mapping: ICAO Doc 9303-11, 4.4.3.3.2 and figure 2.
     */
    BnPtr pseudo_random_number() const
    {
        const bool short_key = key_length == 16;
        const auto c0        = BufferHelper::fromHexString(
            short_key ? "a668892a7c41e3ca739f40b057d85904"
                      : "d463d65234124ef7897054986dca0a174e28df758cbaa03f240616414d5a1676");
        const auto c1 = BufferHelper::fromHexString(
            short_key ? "a4e136ac725f738b01c1f60217c188ad"
                      : "54bd7255f0aaf831bec3423fcf39d69b6cbf066677d0faae5aadd99df8e53517");
        check(nonce.size() == c0.size() && mapping_nonce.size() == key_length,
              "Invalid PACE nonce length.");

        ByteVector key, number;
        security::SecureZeroGuard guard({&key, &number});
        cipher->cipher(nonce, key, mapping_nonce);
        const int bits = BN_num_bits(group->prime()) + 64;
        while (static_cast<int>(number.size() * 8) < bits)
        {
            key.resize(key_length);
            ByteVector block, next;
            cipher->cipher(c1, block, key);
            cipher->cipher(c0, next, key);
            number.insert(number.end(), block.begin(), block.end());
            key = next;
        }
        auto result    = new_bn();
        const auto ctx = BnCtxPtr(BN_CTX_secure_new());
        check(ctx && BN_mod(result.get(), import_bn(number).get(), group->prime(),
                            ctx.get()) == 1 &&
                  !BN_is_zero(result.get()),
              "PACE integrated mapping failed.");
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
        TLV key_tlv(group->tag());
        key_tlv.value(peer_public_key);
        auto content   = oid_tlv.compute_der();
        const auto key = key_tlv.compute_der();
        content.insert(content.end(), key.begin(), key.end());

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
    if (info.version_ != 2 || info.oid_.size() != ID_PACE.size() + 2 ||
        !std::equal(ID_PACE.begin(), ID_PACE.end(), info.oid_.begin()))
        return false;
    const uint8_t mapping = info.oid_[8];
    const uint8_t cipher  = info.oid_[9];
    // There is no Chip Authentication Mapping with 3DES.
    return ((mapping >= DH_GM && mapping <= ECDH_IM) || mapping == ECDH_CAM) &&
           cipher >= (mapping == ECDH_CAM ? 2 : 1) && cipher <= 4 &&
           create_group(mapping, info.parameter_id_) != nullptr;
}

std::shared_ptr<EPassPACEInfo>
EPassPACE::select_info(const std::vector<EPassPACEInfo> &infos)
{
    // The last byte is ordered by strength: 3DES, AES-128, AES-192 and AES-256. Then, the
    // Chip Authentication Mapping gives more information, and ECDH is faster than DH.
    const auto rank = [](const EPassPACEInfo &info) {
        static const int MAPPING_RANKS[] = {0, 2, 4, 1, 3, 0, 5};
        return std::make_pair(info.oid_[9], MAPPING_RANKS[info.oid_[8]]);
    };
    std::shared_ptr<EPassPACEInfo> best;
    for (const auto &info : infos)
    {
        if (is_supported(info) && (!best || rank(info) > rank(*best)))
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

    impl_->mapping = info.oid_[8];
    impl_->group   = create_group(impl_->mapping, info.parameter_id_);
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

bool EPassPACE::has_integrated_mapping() const
{
    return is_integrated(impl_->mapping);
}

bool EPassPACE::has_chip_authentication() const
{
    return impl_->mapping == ECDH_CAM;
}

ByteVector EPassPACE::generate_mapping_data(const ByteVector &secret)
{
    if (has_integrated_mapping())
    {
        impl_->mapping_nonce =
            secret.empty() ? RandomHelper::bytes(impl_->key_length) : secret;
        return impl_->mapping_nonce;
    }
    impl_->mapping_key = impl_->private_key(secret);
    impl_->public_key =
        impl_->group->power(impl_->group->generator(), impl_->mapping_key.get());
    return impl_->public_key;
}

void EPassPACE::map_nonce(const ByteVector &data)
{
    check(!impl_->nonce.empty(), "Unexpected PACE step.");
    const auto &group = *impl_->group;
    if (has_integrated_mapping())
    {
        // Only the side that did not generate the additional nonce receives it.
        if (impl_->mapping_nonce.empty())
            impl_->mapping_nonce = data;
        impl_->generator = group.map(impl_->pseudo_random_number().get());
        return;
    }

    check(impl_->mapping_key != nullptr, "Unexpected PACE step.");
    impl_->chip_mapping_key = group.validate(data);
    check(impl_->chip_mapping_key != impl_->public_key, "The PACE public keys must differ.");

    // G' = s * G + H
    auto shared = group.power(impl_->chip_mapping_key, impl_->mapping_key.get());
    auto mapped = group.power(group.generator(), import_bn(impl_->nonce).get());
    security::SecureZeroGuard guard({&shared, &mapped});
    impl_->generator = group.combine(mapped, shared);
    impl_->mapping_key.reset();
}

ByteVector EPassPACE::generate_ephemeral_key(const ByteVector &private_key)
{
    check(!impl_->generator.empty(), "Unexpected PACE step.");
    impl_->ephemeral_key = impl_->private_key(private_key);
    impl_->public_key =
        impl_->group->power(impl_->generator, impl_->ephemeral_key.get());
    return impl_->public_key;
}

void EPassPACE::agree(const ByteVector &chip_public_key)
{
    check(impl_->ephemeral_key != nullptr, "Unexpected PACE step.");
    impl_->chip_public_key = impl_->group->validate(chip_public_key);
    check(impl_->chip_public_key != impl_->public_key, "The PACE public keys must differ.");

    auto shared = impl_->group->power(impl_->chip_public_key, impl_->ephemeral_key.get());
    auto secret = impl_->group->secret(shared);
    security::SecureZeroGuard guard({&shared, &secret});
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

void EPassPACE::set_chip_authentication_data(const ByteVector &encrypted)
{
    check(has_chip_authentication() && !impl_->ks_enc.empty(), "Unexpected PACE step.");
    const size_t block = impl_->cipher->getBlockSize();
    check(!encrypted.empty() && encrypted.size() % block == 0,
          "Invalid Chip Authentication Data length.");
    // ICAO Doc 9303-11, 4.4.3.5.4: IV = E(KSenc, -1)
    ByteVector iv, data;
    impl_->cipher->cipher(ByteVector(block, 0xFF), iv, impl_->ks_enc);
    impl_->cipher->decipher(encrypted, data, impl_->ks_enc, iv);
    impl_->chip_data = ISO24727Crypto::unpad(data);
}

bool EPassPACE::verify_chip(const ByteVector &chip_public_key) const
{
    if (!has_chip_authentication() || impl_->chip_data.empty())
        return false;
    const auto number = import_bn(impl_->chip_data);
    if (BN_is_zero(number.get()) || BN_cmp(number.get(), impl_->group->order()) >= 0)
        return false;
    return impl_->group->power(impl_->group->validate(chip_public_key), number.get()) ==
           impl_->chip_mapping_key;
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

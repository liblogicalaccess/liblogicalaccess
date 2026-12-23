/**
 * Host side PACE and secure messaging of the electronic documents, without a card:
 * - the worked examples of ICAO Doc 9303-11, appendices F to I,
 * - AES secure messaging, with reference values computed with the OpenSSL command line,
 * - full reads of a simulated document, including the detection of its copies.
 */

#include "epass_test_signer.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/epass/epassaccessinfo.hpp>
#include <logicalaccess/plugins/cards/epass/epasschip.hpp>
#include <logicalaccess/plugins/cards/epass/epasschipauthentication.hpp>
#include <logicalaccess/plugins/cards/epass/epasscrypto.hpp>
#include <logicalaccess/plugins/cards/epass/epassidentitycardservice.hpp>
#include <logicalaccess/plugins/cards/epass/epasspace.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/epassiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>
#include <logicalaccess/tlv.hpp>

#include <numeric>

#include <openssl/core_names.h>
#include <openssl/dh.h>
#include <openssl/rsa.h>

using namespace logicalaccess;

namespace
{
ByteVector hex(const std::string &str)
{
    return BufferHelper::fromHexString(str);
}

ByteVector concat(ByteVector a, const ByteVector &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

ByteVector tlv(uint8_t tag, const ByteVector &value)
{
    TLV object(tag);
    object.value(value);
    return object.compute_der();
}

const std::string PACE_OID = "04007F0007020204";

ByteVector pace_info(const std::string &suffix, uint8_t parameter)
{
    return tlv(0x30, concat(concat(tlv(0x06, hex(PACE_OID + suffix)), hex("020102")),
                            {0x02, 0x01, parameter}));
}

// Data of the ICAO example: document number T22000129, 1964-08-12, 2010-10-31.
const std::string MRZ_LINE_2 = "T220001293UTO6408125F1010318<<<<<<<<<<<<<<<0";
const std::string MRZ_LINE_1 = "P<UTODOE<<JANE<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<";
const std::string CAN        = "123456";

const std::string CHIP_MAP_KEY = "04824FBA91C9CBE26BEF53A0EBE7342A3BF178CEA9F45DE0B70AA601651F"
                                 "BA3F5730D8C879AAA9C9F73991E61B58F4D52EB87A0A0C709A49DC637193"
                                 "63CCD13C54";
const std::string CHIP_KEY = "049E880F842905B8B3181F7AF7CAA9F0EFB743847F44A306D2D28C1D9EC65D"
                             "F6DB7764B22277A2EDDC3C265A9F018F9CB852E111B768B326904B59A01937"
                             "76F094";

using PKeyPtr = EPassTestSigner::KeyPtr;

PKeyPtr generate(int type, int parameter, const char *group = nullptr)
{
    std::shared_ptr<EVP_PKEY_CTX> ctx(EVP_PKEY_CTX_new_id(type, nullptr), EVP_PKEY_CTX_free);
    EVP_PKEY *key = nullptr;
    EPassTestSigner::check(ctx && EVP_PKEY_keygen_init(ctx.get()) == 1);
    if (type == EVP_PKEY_RSA)
        EPassTestSigner::check(EVP_PKEY_CTX_set_rsa_keygen_bits(ctx.get(), parameter) == 1);
    else if (type == EVP_PKEY_EC)
        EPassTestSigner::check(
            EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ctx.get(), parameter) == 1);
    else
        EPassTestSigner::check(EVP_PKEY_CTX_set_group_name(ctx.get(), group) == 1);
    EPassTestSigner::check(EVP_PKEY_keygen(ctx.get(), &key) == 1);
    return PKeyPtr(key, EVP_PKEY_free);
}

/**
 * A document that implements the chip side of the protocols.
 */
class FakeDocument : public DataTransport
{
  public:
    bool pace = true;
    bool bac  = true;
    bool wrong_token = false;
    ByteVector card_access = tlv(0x31, pace_info("0202", 13));
    ByteVector oid         = hex(PACE_OID + "0202");
    int parameter          = 13;

    // The protected files, by data group number, and EF.SOD.
    std::map<unsigned char, ByteVector> files = {{1, dg1()}};
    ByteVector sod;

    static ByteVector dg1()
    {
        const auto mrz = MRZ_LINE_1 + MRZ_LINE_2;
        return concat(hex("615B5F1F58"), ByteVector(mrz.begin(), mrz.end()));
    }

    // EF.CardSecurity and the private key of the PACE Chip Authentication Mapping.
    ByteVector card_security;
    EPassTestSigner::KeyPtr cam_key;
    ByteVector chip_data; // Overrides the genuine value.

    // The private keys of the chip, for the Chip and the Active Authentication.
    EPassTestSigner::KeyPtr ca_key;
    ByteVector ca_oid;
    ByteVector ca_key_id;
    bool ca_kat = true;
    EPassTestSigner::KeyPtr aa_key;
    const EVP_MD *aa_digest = EVP_sha256();
    bool aa_opposite        = false;
    int ca_sessions         = 0;
    int aa_signatures       = 0;
    size_t longest_command  = 0;

    static ByteVector rsa_raw(const EPassTestSigner::KeyPtr &key, const ByteVector &data)
    {
        std::shared_ptr<EVP_PKEY_CTX> ctx(EVP_PKEY_CTX_new(key.get(), nullptr),
                                          EVP_PKEY_CTX_free);
        ByteVector out(data.size());
        size_t size = out.size();
        EPassTestSigner::check(
            EVP_PKEY_decrypt_init(ctx.get()) == 1 &&
            EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_NO_PADDING) == 1 &&
            EVP_PKEY_decrypt(ctx.get(), out.data(), &size, data.data(), data.size()) == 1);
        return out;
    }

    int pace_sessions = 0;
    int bac_sessions  = 0;
    ByteVector last_mse;

    ByteVector sendCommand(const ByteVector &command, long int) override
    {
        if (!secure_)
            return process(command);

        if ((command[0] & 0x0C) != 0x0C)
        {
            secure_ = false;
            app_    = false;
            return hex("6982");
        }

        const auto cipher = cipher_;
        const auto ks_enc = ks_enc_;
        const auto ks_mac = ks_mac_;
        increment();
        longest_command     = (std::max)(longest_command, command.size());
        const bool extended = command[4] == 0;
        if (extended)
            EXPECT_EQ(command.size(), 9u + (command[5] << 8 | command[6]));
        const auto objects = TLV::parse_tlvs_der(
            ByteVector(command.begin() + (extended ? 7 : 5),
                       command.end() - (extended ? 2 : 1)),
            true);
        const ByteVector header(command.begin(), command.begin() + 4);
        const ByteVector M = concat(ssc_, ISO24727Crypto::pad(header, cipher->getBlockSize()));
        ByteVector plain(command.begin(), command.begin() + 4);
        plain[0] &= 0xF3;
        ByteVector le;
        // Nothing is decrypted before the checksum is verified.
        const auto checksum = mac(cipher, ks_mac, std::accumulate(
            objects.begin(), objects.end(), M, [](const ByteVector &a, const TLVPtr &b) {
                return b->tag() == 0x8E ? a : concat(a, tlv(b->tag(), b->value()));
            }));
        if (TLV::get_child(objects, 0x8E)->value() != checksum)
        {
            secure_ = false;
            app_    = false;
            return hex("6988");
        }
        for (const auto &object : objects)
        {
            if (object->tag() == 0x8E)
                break;
            if (object->tag() == 0x97)
                le = object->value();
            if (object->tag() == 0x87)
            {
                auto data = object->value();
                data.erase(data.begin());
                cipher->decipher(data, data, ks_enc, iv(cipher, ks_enc));
                data = ISO24727Crypto::unpad(data);
                if (extended)
                    plain = concat(plain, {0, static_cast<uint8_t>(data.size() >> 8)});
                plain.push_back(static_cast<uint8_t>(data.size()));
                plain = concat(plain, data);
            }
        }
        plain = concat(plain, le);

        auto response = process(plain);
        const ByteVector status(response.end() - 2, response.end());
        response.resize(response.size() - 2);

        increment();
        ByteVector body;
        if (!response.empty())
        {
            cipher->cipher(ISO24727Crypto::pad(response, cipher->getBlockSize()), response,
                           ks_enc, iv(cipher, ks_enc));
            body = tlv(0x87, concat({0x01}, response));
        }
        body = concat(body, tlv(0x99, status));
        body = concat(body, tlv(0x8E, mac(cipher, ks_mac, concat(ssc_, body))));
        // The new keys are used from the next command.
        if (!ca_secret_.empty())
        {
            const uint8_t strength = ca_oid.back();
            const std::string name = strength == 1 ? "3des" : "aes";
            const size_t length    = strength == 1 ? 16 : 8 * strength;
            open(name, EPassCrypto::derive_key(ca_secret_, 1, name, length),
                 EPassCrypto::derive_key(ca_secret_, 2, name, length), {});
            ca_secret_.clear();
            ++ca_sessions;
        }
        // A short response is limited to 256 bytes.
        EXPECT_TRUE(extended || body.size() <= 256);
        return concat(body, status);
    }

    std::string getTransportType() const override { return "Fake"; }
    bool connect() override { return true; }
    void disconnect() override {}
    bool isConnected() override { return true; }
    std::string getName() const override { return "Fake"; }
    void serialize(boost::property_tree::ptree &) override {}
    void unSerialize(boost::property_tree::ptree &) override {}
    std::string getDefaultXmlNodeName() const override { return "Fake"; }

  protected:
    void send(const ByteVector &) override {}
    ByteVector receive(long int) override { return {}; }

  private:
    void increment()
    {
        for (size_t i = ssc_.size(); i-- > 0 && ++ssc_[i] == 0;)
            ;
    }

    ByteVector iv(const std::shared_ptr<openssl::SymmetricCipher> &cipher,
                  const ByteVector &key) const
    {
        ByteVector result(cipher->getBlockSize(), 0);
        if (result.size() == 16)
            cipher->cipher(ssc_, result, key);
        return result;
    }

    static ByteVector mac(const std::shared_ptr<openssl::SymmetricCipher> &cipher,
                          const ByteVector &key, const ByteVector &data)
    {
        return EPassCrypto().compute_mac(
            cipher, ISO24727Crypto::pad(data, cipher->getBlockSize()), key);
    }

    void open(const std::string &cipher, const ByteVector &enc, const ByteVector &mac_key,
              const ByteVector &ssc)
    {
        if (cipher == "aes")
            cipher_ = std::make_shared<openssl::AESCipher>();
        else
            cipher_ = std::make_shared<openssl::DESCipher>();
        ks_enc_ = enc;
        ks_mac_ = mac_key;
        ssc_    = ssc.empty() ? ByteVector(cipher_->getBlockSize(), 0) : ssc;
        secure_ = true;
    }

    ByteVector process(const ByteVector &apdu)
    {
        ByteVector data;
        if (apdu.size() > 7 && apdu[4] == 0)
            data = ByteVector(apdu.begin() + 7,
                              apdu.begin() + 7 + (apdu[5] << 8 | apdu[6]));
        else if (apdu.size() > 5)
            data = ByteVector(apdu.begin() + 5, apdu.begin() + 5 + apdu[4]);
        switch (apdu[1])
        {
        case 0xA4: return select(apdu, data);
        case 0xB0:
        {
            const size_t offset = apdu[2] << 8 | apdu[3];
            if (file_.empty() || offset + apdu[4] > file_.size())
                return hex("6B00");
            return concat(ByteVector(file_.begin() + offset,
                                     file_.begin() + offset + apdu[4]),
                          hex("9000"));
        }
        case 0x22:
            if (apdu[2] == 0x41)
                return mse_chip_authentication(apdu[3], data);
            return mse(data);
        case 0x86:
            if (ca_selected_)
            {
                ca_selected_ = false;
                const auto object = TLV::parse_tlvs_der(data, true).at(0);
                agree(TLV::parse_tlvs_der(object->value(), true).at(0)->value());
                return hex("7C009000");
            }
            return general_authenticate(apdu[0], data);
        case 0x88: return internal_authenticate(data);
        case 0x84:
            if (!bac || !app_)
                return hex("6982");
            return concat(rnd_ic_, hex("9000"));
        case 0x82: return external_authenticate(data);
        default: return hex("6D00");
        }
    }

    ByteVector select(const ByteVector &apdu, const ByteVector &data)
    {
        file_.clear();
        if (apdu[2] == 0x04)
        {
            if (pace && !bac && !secure_)
                return hex("6982");
            app_ = true;
            return hex("9000");
        }
        if (data == hex("3F00"))
        {
            app_ = false;
            return hex("9000");
        }
        if (data == hex("011D") && !app_)
        {
            if (!secure_)
                return hex("6982");
            file_ = card_security;
            return file_.empty() ? hex("6A82") : hex("9000");
        }
        if (data == hex("011C") && !app_ && pace)
        {
            file_ = card_access;
            return hex("9000");
        }
        if (data.size() == 2 && data[0] == 0x01 && app_)
        {
            if (!secure_)
                return hex("6982");
            const auto file = files.find(data[1]);
            if (file != files.end())
                file_ = file->second;
            else if (data[1] == 0x1D)
                file_ = sod;
            return file_.empty() ? hex("6A82") : hex("9000");
        }
        return hex("6A82");
    }

    ByteVector mse_chip_authentication(uint8_t p2, const ByteVector &data)
    {
        if (!ca_key || !secure_ || (p2 == 0xA6 && (!ca_kat || ca_oid.back() != 1)))
            return hex("6A80");
        const auto objects = TLV::parse_tlvs_der(data, true);
        const auto key_id  = TLV::get_child(objects, 0x84, false);
        EXPECT_EQ(ca_key_id, key_id ? key_id->value() : ByteVector());
        if (p2 == 0xA6)
            agree(TLV::get_child(objects, 0x91)->value());
        else
        {
            EXPECT_EQ(ca_oid, TLV::get_child(objects, 0x80)->value());
            ca_selected_ = true;
        }
        return hex("9000");
    }

    void agree(ByteVector public_key)
    {
        if (EVP_PKEY_get_base_id(ca_key.get()) != EVP_PKEY_EC)
            public_key.insert(public_key.begin(),
                              EVP_PKEY_get_size(ca_key.get()) - public_key.size(), 0);
        EPassTestSigner::KeyPtr peer(EVP_PKEY_new(), EVP_PKEY_free);
        std::shared_ptr<EVP_PKEY_CTX> ctx(EVP_PKEY_CTX_new(ca_key.get(), nullptr),
                                          EVP_PKEY_CTX_free);
        size_t size = 0;
        EPassTestSigner::check(
            EVP_PKEY_copy_parameters(peer.get(), ca_key.get()) == 1 &&
            EVP_PKEY_set1_encoded_public_key(peer.get(), public_key.data(),
                                             public_key.size()) == 1 &&
            EVP_PKEY_derive_init(ctx.get()) == 1 &&
            (EVP_PKEY_get_base_id(ca_key.get()) == EVP_PKEY_EC ||
             EVP_PKEY_CTX_set_dh_pad(ctx.get(), 1) == 1) &&
            EVP_PKEY_derive_set_peer(ctx.get(), peer.get()) == 1 &&
            EVP_PKEY_derive(ctx.get(), nullptr, &size) == 1);
        ca_secret_.resize(size);
        EPassTestSigner::check(EVP_PKEY_derive(ctx.get(), ca_secret_.data(), &size) == 1);
    }

    ByteVector internal_authenticate(const ByteVector &challenge)
    {
        if (!aa_key || !secure_)
            return hex("6D00");
        EXPECT_EQ(8, challenge.size());
        ++aa_signatures;
        ByteVector signature;
        if (EVP_PKEY_get_base_id(aa_key.get()) == EVP_PKEY_RSA)
        {
            const size_t size = EVP_PKEY_get_size(aa_key.get());
            ByteVector trailer = hex("BC");
            switch (EVP_MD_get_type(aa_digest))
            {
            case NID_sha224: trailer = hex("38CC"); break;
            case NID_sha256: trailer = hex("34CC"); break;
            case NID_sha384: trailer = hex("36CC"); break;
            case NID_sha512: trailer = hex("35CC"); break;
            default: break;
            }
            ByteVector hash(EVP_MD_get_size(aa_digest));
            const ByteVector m1(size - 1 - hash.size() - trailer.size(), 0x5A);
            const auto message = concat(m1, challenge);
            EVP_Digest(message.data(), message.size(), hash.data(), nullptr, aa_digest,
                       nullptr);
            signature = rsa_raw(aa_key, concat(concat(concat(hex("6A"), m1), hash), trailer));
            if (aa_opposite)
            {
                BIGNUM *n = nullptr;
                EVP_PKEY_get_bn_param(aa_key.get(), OSSL_PKEY_PARAM_RSA_N, &n);
                BIGNUM *s = BN_bin2bn(signature.data(), static_cast<int>(size), nullptr);
                BN_sub(s, n, s);
                BN_bn2binpad(s, signature.data(), static_cast<int>(size));
                BN_free(s);
                BN_free(n);
            }
        }
        else
        {
            std::shared_ptr<EVP_MD_CTX> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
            ByteVector der(EVP_PKEY_get_size(aa_key.get()));
            size_t size = der.size();
            EPassTestSigner::check(
                EVP_DigestSignInit(ctx.get(), nullptr, aa_digest, nullptr, aa_key.get()) == 1 &&
                EVP_DigestSign(ctx.get(), der.data(), &size, challenge.data(),
                               challenge.size()) == 1);
            const unsigned char *ptr = der.data();
            std::shared_ptr<ECDSA_SIG> sig(
                d2i_ECDSA_SIG(nullptr, &ptr, static_cast<long>(size)), ECDSA_SIG_free);
            const int half = (EVP_PKEY_get_bits(aa_key.get()) + 7) / 8;
            signature.resize(2 * half);
            BN_bn2binpad(ECDSA_SIG_get0_r(sig.get()), signature.data(), half);
            BN_bn2binpad(ECDSA_SIG_get0_s(sig.get()), signature.data() + half, half);
        }
        return concat(signature, hex("9000"));
    }

    ByteVector mse(const ByteVector &data)
    {
        last_mse           = data;
        const auto objects = TLV::parse_tlvs_der(data, true);
        if (app_ || TLV::get_child(objects, 0x80)->value() != oid)
            return hex("6A80");
        EPassPACEInfo info;
        info.oid_          = oid;
        info.version_      = 2;
        info.parameter_id_ = parameter;
        const auto password = TLV::get_child(objects, 0x83)->value_u1() == 1
                                  ? EPassPACE::encode_mrz(MRZ_LINE_2)
                                  : EPassPACE::encode_can(CAN);
        // Apart from the origin of the nonce, both sides do the same computations.
        chip_.reset(new EPassPACE(info, password));
        return hex("9000");
    }

    /**
     * Mapping key / static key, modulo the order of the curve.
     */
    void compute_chip_data(const ByteVector &mapping_key)
    {
        BIGNUM *key = nullptr, *order = nullptr;
        EVP_PKEY_get_bn_param(cam_key.get(), OSSL_PKEY_PARAM_PRIV_KEY, &key);
        EVP_PKEY_get_bn_param(cam_key.get(), OSSL_PKEY_PARAM_EC_ORDER, &order);
        BIGNUM *mapping =
            BN_bin2bn(mapping_key.data(), static_cast<int>(mapping_key.size()), nullptr);
        BN_CTX *ctx = BN_CTX_new();
        BN_mod_inverse(key, key, order, ctx);
        BN_mod_mul(key, key, mapping, order, ctx);
        chip_data_.resize(BN_num_bytes(order));
        BN_bn2binpad(key, chip_data_.data(), static_cast<int>(chip_data_.size()));
        BN_CTX_free(ctx);
        BN_free(mapping);
        BN_free(order);
        BN_free(key);
    }

    ByteVector general_authenticate(uint8_t cla, const ByteVector &data)
    {
        const auto objects =
            TLV::parse_tlvs_der(TLV::parse_tlvs_der(data, true).at(0)->value(), true);
        ByteVector answer;
        if (objects.empty())
        {
            // The nonces of the Integrated Mapping are longer with AES-192 and AES-256.
            auto nonce = hex("95A3A016522EE98D01E76CB6B98B42C3");
            if (oid.back() > 2)
                nonce = concat(nonce, nonce);
            chip_->set_encrypted_nonce(nonce);
            answer = tlv(0x80, nonce);
        }
        else if (objects[0]->tag() == 0x81)
        {
            const auto mapping_key = ByteVector(20, 0x5A);
            answer                 = tlv(0x82, chip_->has_integrated_mapping()
                                                   ? ByteVector()
                                                   : chip_->generate_mapping_data(mapping_key));
            chip_->map_nonce(objects[0]->value());
            if (cam_key)
                compute_chip_data(mapping_key);
        }
        else if (objects[0]->tag() == 0x83)
        {
            answer = tlv(0x84, chip_->generate_ephemeral_key());
            chip_->agree(objects[0]->value());
        }
        else
        {
            EXPECT_EQ(0x00, cla);
            if (!chip_->verify_token(objects[0]->value()))
                return hex("6300");
            auto token = chip_->get_token();
            if (wrong_token)
                token[0] ^= 1;
            answer = tlv(0x86, token);
            if (!chip_data_.empty())
            {
                ByteVector encryption_iv, encrypted;
                const auto key = chip_->get_session_enc_key();
                const std::shared_ptr<openssl::SymmetricCipher> aes =
                    std::make_shared<openssl::AESCipher>();
                aes->cipher(ByteVector(16, 0xFF), encryption_iv, key);
                aes->cipher(
                    ISO24727Crypto::pad(chip_data.empty() ? chip_data_ : chip_data, 16),
                    encrypted, key, encryption_iv);
                answer = concat(answer, tlv(0x8A, encrypted));
            }
            open(chip_->get_cipher(), chip_->get_session_enc_key(),
                 chip_->get_session_mac_key(), {});
            ++pace_sessions;
        }
        return concat(tlv(0x7C, answer), hex("9000"));
    }

    ByteVector external_authenticate(const ByteVector &data)
    {
        const auto seed = EPassUtils::seed_from_mrz(MRZ_LINE_2);
        const auto kenc = EPassCrypto::derive_key(seed, 1, "3des", 16);
        const auto kmac = EPassCrypto::derive_key(seed, 2, "3des", 16);
        std::shared_ptr<openssl::SymmetricCipher> des =
            std::make_shared<openssl::DESCipher>();

        const ByteVector e_ifd(data.begin(), data.begin() + 32);
        if (mac(des, kmac, e_ifd) != ByteVector(data.begin() + 32, data.end()))
            return hex("6300");
        ByteVector s;
        des->decipher(e_ifd, s, kenc);
        const ByteVector rnd_ifd(s.begin(), s.begin() + 8);

        const auto k_ic = hex("0B4F80323EB3191CB04970CB4052790B");
        ByteVector e_ic;
        des->cipher(concat(concat(rnd_ic_, rnd_ifd), k_ic), e_ic, kenc);
        ByteVector session_seed(k_ic);
        for (size_t i = 0; i < 16; ++i)
            session_seed[i] ^= s[16 + i];
        open("3des", EPassCrypto::derive_key(session_seed, 1, "3des", 16),
             EPassCrypto::derive_key(session_seed, 2, "3des", 16),
             concat(ByteVector(rnd_ic_.begin() + 4, rnd_ic_.end()),
                    ByteVector(rnd_ifd.begin() + 4, rnd_ifd.end())));
        ++bac_sessions;
        return concat(concat(e_ic, mac(des, kmac, e_ic)), hex("9000"));
    }

    const ByteVector rnd_ic_ = BufferHelper::fromHexString("4608F91988702212");
    bool app_    = false;
    bool secure_ = false;
    bool ca_selected_ = false;
    ByteVector ca_secret_;
    ByteVector file_;
    std::unique_ptr<EPassPACE> chip_;
    ByteVector chip_data_;
    std::shared_ptr<openssl::SymmetricCipher> cipher_;
    ByteVector ks_enc_;
    ByteVector ks_mac_;
    ByteVector ssc_;
};

class EPassDocument : public testing::Test
{
  protected:
    std::shared_ptr<FakeDocument> document = std::make_shared<FakeDocument>();
    std::shared_ptr<EPassISO7816Commands> commands;
    std::shared_ptr<EPassChip> chip = std::make_shared<EPassChip>();

    void SetUp() override
    {
        auto adapter = std::make_shared<ISO7816ReaderCardAdapter>();
        adapter->setDataTransport(document);
        adapter->setResultChecker(std::make_shared<ISO7816ResultChecker>());
        commands = std::make_shared<EPassISO7816Commands>();
        commands->setReaderCardAdapter(adapter);
        chip->setCommands(commands);
        commands->setChip(chip);
    }

    void expectReadable()
    {
        const auto dg1 = commands->readDG1();
        EXPECT_EQ("T22000129", dg1.doc_no_);
        EXPECT_EQ("UTO", dg1.nationality_);
    }
};
}

TEST(test_epass_pace, parse_card_access)
{
    const auto infos = EPassPACE::parse_card_access(
        hex("31143012060A04007F0007020204020202010202010D"));
    ASSERT_EQ(1, infos.size());
    EXPECT_EQ(hex("04007F00070202040202"), infos[0].oid_);
    EXPECT_EQ(2, infos[0].version_);
    EXPECT_EQ(13, infos[0].parameter_id_);
    EXPECT_TRUE(EPassPACE::is_supported(infos[0]));

    EXPECT_THROW(EPassPACE::parse_card_access(hex("3014")), LibLogicalAccessException);
    EXPECT_THROW(EPassPACE::parse_card_access({}), LibLogicalAccessException);
}

TEST(test_epass_pace, select_strongest_supported_info)
{
    // An unknown protocol, DH, 3DES, AES-128, AES-256, and the integrated mapping.
    const auto unknown = tlv(0x30, hex("060904007F000702020302020102"));
    auto content       = unknown;
    for (const auto &entry :
         {pace_info("0104", 2), pace_info("0201", 13), pace_info("0202", 12),
          pace_info("0204", 16), pace_info("0404", 13)})
        content = concat(content, entry);

    const auto infos = EPassPACE::parse_card_access(tlv(0x31, content));
    ASSERT_EQ(5, infos.size());
    const auto best = EPassPACE::select_info(infos);
    ASSERT_TRUE(best != nullptr);
    EXPECT_EQ(hex(PACE_OID + "0204"), best->oid_);
    EXPECT_EQ(16, best->parameter_id_);

    // With the same cipher.
    const auto select = [](const std::vector<ByteVector> &entries) {
        ByteVector set;
        for (const auto &entry : entries)
            set = concat(set, entry);
        const auto selected =
            EPassPACE::select_info(EPassPACE::parse_card_access(tlv(0x31, set)));
        return selected ? selected->oid_.at(8) : 0;
    };
    const auto dh_gm = pace_info("0102", 2), ecdh_gm = pace_info("0202", 13),
               dh_im = pace_info("0302", 2), ecdh_im = pace_info("0402", 13),
               cam = pace_info("0602", 13);
    EXPECT_EQ(6, select({dh_gm, ecdh_gm, dh_im, ecdh_im, cam}));
    EXPECT_EQ(2, select({dh_gm, ecdh_gm, dh_im, ecdh_im}));
    EXPECT_EQ(4, select({dh_gm, dh_im, ecdh_im}));
    EXPECT_EQ(1, select({dh_im, dh_gm}));
    EXPECT_EQ(3, select({dh_im}));

    // An unknown protocol, the wrong kind of domain parameters, a curve that does not have
    // an Integrated Mapping, and 3DES with the Chip Authentication Mapping.
    EXPECT_EQ(0, select({unknown, pace_info("0102", 13), pace_info("0202", 2),
                         pace_info("0402", 10), pace_info("0601", 13), pace_info("0502", 13)}));
}

TEST(test_epass_pace, icao_worked_example)
{
    const auto password = EPassPACE::encode_mrz(MRZ_LINE_2);
    ASSERT_EQ(hex("7E2D2A41C74EA0B38CD36F863939BFA8E9032AAD"), password);
    ASSERT_EQ(hex("89DED1B26624EC1E634C1989302849DD"),
              EPassCrypto::derive_key(password, 3, "aes", 16));

    const auto infos = EPassPACE::parse_card_access(
        hex("31143012060A04007F0007020204020202010202010D"));
    EPassPACE pace(infos.at(0), password);
    pace.set_encrypted_nonce(hex("95A3A016522EE98D01E76CB6B98B42C3"));
    EXPECT_EQ(hex("047ACF3EFC982EC45565A4B155129EFBC74650DCBFA6362D896FC70262E0C2CC5E"
                  "544552DCB6725218799115B55C9BAA6D9F6BC3A9618E70C25AF71777A9C4922D"),
              pace.generate_mapping_data(hex(
                  "7F4EF07B9EA82FD78AD689B38D0BC78CF21F249D953BC46F4C6E19259C010F99")));
    pace.map_nonce(hex(CHIP_MAP_KEY));
    EXPECT_EQ(hex("042DB7A64C0355044EC9DF190514C625CBA2CEA48754887122F3A5EF0D5EDD301C"
                  "3556F3B3B186DF10B857B58F6A7EB80F20BA5DC7BE1D43D9BF850149FBB36462"),
              pace.generate_ephemeral_key(hex(
                  "A73FB703AC1436A18E0CFA5ABB3F7BEC7A070E7A6788486BEE230C4A22762595")));
    pace.agree(hex(CHIP_KEY));

    EXPECT_EQ("aes", pace.get_cipher());
    EXPECT_EQ(hex("F5F0E35C0D7161EE6724EE513A0D9A7F"), pace.get_session_enc_key());
    EXPECT_EQ(hex("FE251C7858B356B24514B3BD5F4297D1"), pace.get_session_mac_key());
    EXPECT_EQ(hex("C2B0BD78D94BA866"), pace.get_token());
    EXPECT_TRUE(pace.verify_token(hex("3ABB9674BCE93C08")));
    EXPECT_FALSE(pace.verify_token(hex("3ABB9674BCE93C09")));
    EXPECT_FALSE(pace.verify_token({}));
}

// ICAO Doc 9303-11, appendix G.2.
TEST(test_epass_pace, icao_dh_generic_mapping)
{
    EPassPACE pace(EPassPACE::parse_card_access(tlv(0x31, pace_info("0102", 0))).at(0),
                   EPassPACE::encode_mrz(MRZ_LINE_2));
    pace.set_encrypted_nonce(hex("854D8DF5827FA6852D1A4FA701CDDDCA"));
    EXPECT_EQ(
        hex("23FB3749EA030D2A25B278D2A562047ADE3F01B74F17A15402CB7352CA7D2B3E"
            "B71C343DB13D1DEBCE9A3666DBCFC920B49174A602CB47965CAA73DC702489A4"
            "4D41DB914DE9613DC5E98C94160551C0DF86274B9359BC0490D01B03AD54022D"
            "CB4F57FAD6322497D7A1E28D46710F461AFE710FBBBC5F8BA166F4311975EC6C"),
        pace.generate_mapping_data(hex("5265030F751F4AD18B08AC565FC7AC952E41618D")));
    pace.map_nonce(hex(
        "78879F57225AA8080D52ED0FC890A4B25336F699AA89A2D3A189654AF70729E6"
        "23EA5738B26381E4DA19E004706FACE7B235C2DBF2F38748312F3C98C2DD4882"
        "A41947B324AA1259AC22579DB93F7085655AF30889DBB845D9E6783FE42C9F24"
        "49400306254C8AE8EE9DD812A804C0B66E8CAFC14F84D8258950A91B44126EE6"));
    EXPECT_EQ(
        hex("907D89E2D425A178AA81AF4A7774EC8E388C115CAE67031E85EECE520BD91155"
            "1B9AE4D04369F29A02626C86FBC6747CC7BC352645B6161A2A42D44EDA80A08F"
            "A8D61B76D3A154AD8A5A51786B0BC07147057871A922212C5F67F43173172236"
            "B7747D1671E6D692A3C7D40A0C3C5CE397545D015C175EB5130551EDBC2EE5D4"),
        pace.generate_ephemeral_key(hex("89CCD99B0E8D3B1F11E1296DCA68EC53411CF2CA")));
    pace.agree(hex(
        "075693D9AE941877573E634B6E644F8E60AF17A0076B8B123D9201074D36152B"
        "D8B3A213F53820C42ADC79AB5D0AEEC3AEFB91394DA476BD97B9B14D0A65C1FC"
        "71A0E019CB08AF55E1F729005FBA7E3FA5DC41899238A250767A6D46DB974064"
        "386CD456743585F8E5D90CC8B4004B1F6D866C79CE0584E49687FF61BC29AEA1"));
    EXPECT_EQ(hex("2F7F46ADCC9E7E521B45D192FAFA9126"), pace.get_session_enc_key());
    EXPECT_EQ(hex("805A1D27D45A5116F73C54469462B7D8"), pace.get_session_mac_key());
    EXPECT_EQ(hex("B46DD9BD4D98381F"), pace.get_token());
    EXPECT_TRUE(pace.verify_token(hex("917F37B5C0E6D8D1")));
}

namespace
{
// The examples of the appendix H use the key of an unknown password: encrypt their nonce
// with the one of the test document.
ByteVector encrypt_nonce(const std::string &nonce)
{
    const std::shared_ptr<openssl::SymmetricCipher> aes =
        std::make_shared<openssl::AESCipher>();
    ByteVector encrypted;
    aes->cipher(hex(nonce), encrypted,
                EPassCrypto::derive_key(EPassPACE::encode_mrz(MRZ_LINE_2), 3, "aes", 16));
    return encrypted;
}
}

// ICAO Doc 9303-11, appendix H.1.
TEST(test_epass_pace, icao_ecdh_integrated_mapping)
{
    EPassPACE pace(EPassPACE::parse_card_access(tlv(0x31, pace_info("0402", 13))).at(0),
                   EPassPACE::encode_mrz(MRZ_LINE_2));
    pace.set_encrypted_nonce(encrypt_nonce("2923BE84E16CD6AE529049F1F1BBE9EB"));
    const auto nonce = hex("5DD4CBFC96F5453B130D890A1CDBAE32");
    EXPECT_EQ(nonce, pace.generate_mapping_data(nonce));
    pace.map_nonce({});
    EXPECT_EQ(
        hex("0489CBA23FFE96AA18D824627C3E934E54A9FD0B87A95D1471DC1C0ABFDCD640"
            "D46755DE9B7B778280B6BEBD57439ADFEB0E21FD4ED6DF42578C13418A59B34C"
            "37"),
        pace.generate_ephemeral_key(
            hex("A73FB703AC1436A18E0CFA5ABB3F7BEC7A070E7A6788486BEE230C4A22762595")));
    pace.agree(hex("0467F78E5F7F7686082B293E8D087E056916D0F74BC01A5F8957D0DE45691E51E8"
                   "932B69A962B52A0985AD2C0A271EE6A13A8ADDDCD1A3A994B9DED257F4D22753"));
    EXPECT_EQ(hex("0D3FEB33251A6370893D62AE8DAAF51B"), pace.get_session_enc_key());
    EXPECT_EQ(hex("B01E89E3D9E8719E586B50B4A7506E0B"), pace.get_session_mac_key());
    EXPECT_EQ(hex("450F02B86F6A0909"), pace.get_token());
    EXPECT_TRUE(pace.verify_token(hex("75D4D96E8D5B0308")));
}

// ICAO Doc 9303-11, appendix H.2.
TEST(test_epass_pace, icao_dh_integrated_mapping)
{
    EPassPACE pace(EPassPACE::parse_card_access(tlv(0x31, pace_info("0302", 0))).at(0),
                   EPassPACE::encode_mrz(MRZ_LINE_2));
    pace.set_encrypted_nonce(encrypt_nonce("FA5B7E3E49753A0DB9178B7B9BD898C8"));
    pace.generate_mapping_data(hex("B3A6DB3C870C3E99245E0D1C06B747DE"));
    pace.map_nonce({});
    // The private key of the example, modulo the order of the group.
    EXPECT_EQ(
        hex("0F0CC62945A8029251FB7EF3C094E12EC68E4EF07F27CB9D9CD04C5C4250FAE0"
            "E4F8A951557E929AEB48E5C6DD47F2F5CD7C351A9BD2CD722C07EDE166770F08"
            "FFCB370262CF308DD7B07F2E0DA9CAAA1492344C852906919538C98A4BA4187E"
            "76CE9D87832386D319CE2E043C3343AEAE6EDBA1A9894DC5094D22F7FE1351D5"),
        pace.generate_ephemeral_key(hex("89CCD99B0E8D3B1F11E1296DCA68EC53411CF2CA")));
    pace.agree(hex(
        "928D9A0F9DBA450F13FC859C6F290D1D36E42431138A4378500BEB4E0401854C"
        "FF111F71CB6DC1D0335807A11388CC8EAA87B07907AAD9FBA6B169AF6D8C26AF"
        "8DDDC39ADC3AD2E3FF882B84D23E9768E95A80E4746FB07A9767679FE92133B4"
        "D379935C771BD7FBED6C7BB4B1708B275EA75679524CDC9C6A91370CC662A2F3"));
    EXPECT_EQ(hex("01AFC10CF87BE36D8179E87370171F07"), pace.get_session_enc_key());
    EXPECT_EQ(hex("23F0FBD05FD6C7B8B88F4C8309669061"), pace.get_session_mac_key());
    EXPECT_EQ(hex("55D61977CBF5307E"), pace.get_token());
    EXPECT_TRUE(pace.verify_token(hex("C2F04230187E1525")));
}

// The ICAO examples only use AES-128. These values come from another implementation.
TEST(test_epass_pace, integrated_mapping_with_other_ciphers)
{
    const std::vector<std::string> expected = {
        // 3DES
        "043E126C1595AF2C04D503F6861829E4C4941B50D6D5BAB0B963B75FAF6275C5"
        "087B32AD8ECA3E562DB8430D30EF7691E82811A7DB6C02C6247F5BAC94056C00"
        "D5",
        // AES-192
        "0495A97B0C2B2CBDB8ADA28DD69F415851FE4636CA6E06336F20F3EE528DF9D3"
        "4A651C4EA055B6FB970216921C33EC0A8FF6F9857EF21F955E3BCEB08B4A8414"
        "41",
        // AES-256
        "048BFD910DAECD7C8FE8A43B218D3387038FE7D92B74D4FC14DE4A80E01876D1"
        "0746406F81CF9463320DBD78F65497EFC19E1E1A9A713FBEB3D758630ABC3539"
        "75"};
    const auto range = [](uint8_t first, size_t size) {
        ByteVector data(size);
        std::iota(data.begin(), data.end(), first);
        return data;
    };
    size_t index = 0;
    for (const uint8_t cipher : {1, 3, 4})
    {
        SCOPED_TRACE(+cipher);
        const std::string name = cipher == 1 ? "3des" : "aes";
        const size_t length    = cipher == 1 ? 16 : 8 * cipher;
        const auto password    = EPassPACE::encode_mrz(MRZ_LINE_2);
        const auto key         = EPassCrypto::derive_key(password, 3, name, length);
        const auto nonce       = range(0, cipher == 1 ? 16 : 32);
        ByteVector encrypted;
        std::shared_ptr<openssl::SymmetricCipher> algorithm =
            std::make_shared<openssl::AESCipher>();
        if (cipher == 1)
            algorithm = std::make_shared<openssl::DESCipher>();
        algorithm->cipher(nonce, encrypted, key);

        EPassPACE pace(EPassPACE::parse_card_access(
                           tlv(0x31, pace_info("040" + std::to_string(cipher), 13)))
                           .at(0),
                       password);
        pace.set_encrypted_nonce(encrypted);
        pace.generate_mapping_data(range(0x20, length));
        pace.map_nonce({});
        EXPECT_EQ(hex(expected[index++]),
                  pace.generate_ephemeral_key(hex(
                      "A73FB703AC1436A18E0CFA5ABB3F7BEC7A070E7A6788486BEE230C4A22762595")));
    }
}

// ICAO Doc 9303-11, appendix I.
TEST(test_epass_pace, icao_chip_authentication_mapping)
{
    EPassPACE pace(EPassPACE::parse_card_access(tlv(0x31, pace_info("0602", 13))).at(0),
                   hex("894D03F148C6265E89845B218856EA34D00EF8E8"));
    pace.set_encrypted_nonce(hex("CB60E8E0D85B76A9BD304747C2AD42E2"));
    pace.generate_mapping_data(
        hex("5D8BB87BD74D985A4B7D4325B9F7B976FE835122773400798914AA22738135CC"));
    pace.map_nonce(hex("04A234236AA9B9621E8EFB73B5245C0E09D2576E5277183C1208BDD55280CAE8B3"
                       "04F365713A356E65A451E165ECC9AC0AC46E3771342C8FE5AEDD092685338E23"));
    pace.generate_ephemeral_key(
        hex("76ECFDAA9841C323A3F5FC5E88B88DB3EFF7E35EBF57A7E6946CB630006C2120"));
    pace.agree(hex("0402AD566F3C6EC7F9324509AD50A51FA52030782A4968FCFEDF737DAEA9933331"
                   "11C3B9B4C2287789BD137E7F8AA882E2A3C633CCD6ECC2C63C57AD401A09C2E1"));
    EXPECT_EQ(hex("0A9DA4DB03BDDE39FC5202BC44B2E89E"), pace.get_session_enc_key());
    EXPECT_EQ(hex("E86BD06018A1CD3B"), pace.get_token());
    EXPECT_TRUE(pace.verify_token(hex("8596CF055C67C1A3")));

    const auto infos =
        tlv(0x31, hex("3062060904007F000702020102305230"
                      "0C060704007F0007010202010D034200"
                      "041872709494399E7470A6431BE25E83"
                      "EEE24FEA568C2ED28DB48E05DB3A610D"
                      "C884D256A40E35EFCB59BF6753D3A489"
                      "D28C7A4D973C2DA138A6E7A4A08F68E1"
                      "6F02010D"));
    const EPassCardSecurity file(EPassTestSigner().card_security(infos));
    EXPECT_TRUE(file.verify_signature());
    EXPECT_TRUE(file.get_public_key(12).empty());
    const auto key = file.get_public_key(13);
    ASSERT_EQ(65, key.size());

    EXPECT_FALSE(pace.verify_chip(key));
    pace.set_chip_authentication_data(hex("1EEA964DAAE372AC990E3EFDE6333353BFC89A6704D93DA8"
                                          "798CF77F5B7A54BD10CBA372B42BE0B9B5F28AA8DE2F4F92"));
    EXPECT_TRUE(pace.verify_chip(key));
    EXPECT_FALSE(pace.verify_chip(hex(CHIP_KEY)));
}

TEST(test_epass_pace, invalid_dh_public_keys_are_rejected)
{
    const auto password = EPassPACE::encode_can(CAN);
    const auto info = EPassPACE::parse_card_access(tlv(0x31, pace_info("0102", 1))).at(0);
    EPassPACE pace(info, password);
    pace.set_encrypted_nonce(ByteVector(16, 1));
    pace.generate_mapping_data();

    BIGNUM *p = nullptr;
    EVP_PKEY_get_bn_param(generate(EVP_PKEY_DHX, 0, "dh_2048_224").get(),
                          OSSL_PKEY_PARAM_FFC_P, &p);
    ByteVector prime(BN_num_bytes(p));
    BN_bn2bin(p, prime.data());
    BN_free(p);
    auto minus_one = prime;
    --minus_one.back();
    // 2 is not in the subgroup.
    for (const auto &key : {ByteVector(), hex("00"), hex("01"), hex("02"), minus_one, prime,
                            ByteVector(256, 0xFF)})
        EXPECT_THROW(pace.map_nonce(key), LibLogicalAccessException);
}

TEST(test_epass_pace, invalid_chip_data_is_rejected)
{
    const auto info = EPassPACE::parse_card_access(tlv(0x31, pace_info("0202", 13))).at(0);
    EPassPACE pace(info, EPassPACE::encode_can(CAN));
    EXPECT_THROW(pace.set_encrypted_nonce(hex("0102")), LibLogicalAccessException);
    EXPECT_THROW(pace.map_nonce(hex(CHIP_MAP_KEY)), LibLogicalAccessException);
    pace.set_encrypted_nonce(ByteVector(16, 1));
    const auto own = pace.generate_mapping_data();

    auto off_curve = hex(CHIP_MAP_KEY);
    off_curve.back() ^= 1;
    EXPECT_THROW(pace.map_nonce(off_curve), LibLogicalAccessException);
    EXPECT_THROW(pace.map_nonce({0x00}), LibLogicalAccessException);
    EXPECT_THROW(pace.map_nonce(own), LibLogicalAccessException);
    EXPECT_THROW(pace.get_token(), LibLogicalAccessException);
}

TEST(test_epass_pace, aes_128_secure_messaging)
{
    EPassCrypto crypto;
    crypto.start_session("aes", hex("F5F0E35C0D7161EE6724EE513A0D9A7F"),
                         hex("FE251C7858B356B24514B3BD5F4297D1"));
    EXPECT_EQ(hex("0CA4040C1D871101752F676B09FAC86A87D632749A49C7CC8E08C18BA1FCE707BD9F00"),
              crypto.encrypt_apdu(hex("00A4040C07A0000002471001")));
    EXPECT_EQ(hex("9000"),
              crypto.decrypt_rapdu(hex("990290008E08BEA7B381C494A0799000")));
    EXPECT_EQ(hex("0CB000000D9701048E08AA6BA54F44DF836400"),
              crypto.encrypt_apdu(hex("00B0000004")));
    EXPECT_EQ(hex("60145F019000"),
              crypto.decrypt_rapdu(hex("871101645C0B1F998A088278D07942BBE94B60990290008E0894"
                                       "A33C6AA2D8CCC89000")));
}

TEST(test_epass_pace, aes_256_secure_messaging_with_long_response)
{
    ByteVector ks_enc, ks_mac, data;
    for (uint8_t i = 0; i < 32; ++i)
    {
        ks_enc.push_back(i);
        ks_mac.push_back(32 + i);
    }
    for (uint8_t i = 0; i < 130; ++i)
        data.push_back(i);

    // The counter carries over two bytes.
    ByteVector ssc(16, 0);
    ssc[15]     = 0xFF;
    auto cipher = std::make_shared<openssl::AESCipher>();
    EXPECT_EQ(hex("0CA4020C1D871101F112406EB483B588627B310F7722631A8E0855639329107096A200"),
              EPassCrypto().encrypt_apdu(cipher, hex("00A4020C02011E"), ks_enc, ks_mac, ssc));
    ssc[14] = 1;
    ssc[15] = 0;
    const auto response =
        hex("87819101ECFECB2075F74B3DA27212EA036D6C4064049D730367D563F189D6AA7FB5BAF00C7C4712"
            "98F48047DBA6C4C671D25E2966F3B2EF73F362785C284D02FBF6631D7E0384A14A0707E1764081D8"
            "2B333027383C079CED6B9EF5232C19A2641AAE03A53C232ACB095144DBB5A08F458F503064C6622B"
            "EF2A8C81742EDFD034EADBE0CB21AFDE495767F7B21F6CEFE229C18B990290008E0840DEF588E05B"
            "9EA39000");
    EXPECT_EQ(concat(data, hex("9000")),
              EPassCrypto().decrypt_rapdu(cipher, response, ks_enc, ks_mac, ssc));

    auto altered = response;
    altered[10] ^= 1;
    EXPECT_THROW(EPassCrypto().decrypt_rapdu(cipher, altered, ks_enc, ks_mac, ssc),
                 LibLogicalAccessException);
}

TEST(test_epass_pace, unprotected_response_is_not_trusted)
{
    EPassCrypto crypto;
    crypto.start_session("aes", ByteVector(16, 1), ByteVector(16, 2));
    EXPECT_THROW(crypto.decrypt_rapdu(hex("9000")), LibLogicalAccessException);
    EXPECT_TRUE(crypto.secureMode());
    // The card aborted the session.
    EXPECT_EQ(hex("6988"), crypto.decrypt_rapdu(hex("6988")));
    EXPECT_FALSE(crypto.secureMode());
}

TEST_F(EPassDocument, pace_only)
{
    document->bac = false;
    ASSERT_TRUE(commands->authenticate(MRZ_LINE_2));
    expectReadable();
    EXPECT_EQ(1, document->pace_sessions);
    // The domain parameters are not ambiguous.
    EXPECT_EQ(hex("800A04007F00070202040202830101"), document->last_mse);
}

TEST_F(EPassDocument, every_cipher_and_curve)
{
    document->bac = false;
    int sessions  = 0;
    for (uint8_t cipher = 1; cipher <= 4; ++cipher)
    {
        for (uint8_t curve = 8; curve <= 18; ++curve)
        {
            SCOPED_TRACE(testing::Message() << "cipher " << +cipher << " curve " << +curve);
            document->oid         = hex(PACE_OID + "020" + std::to_string(cipher));
            document->parameter   = curve;
            document->card_access =
                tlv(0x31, pace_info("020" + std::to_string(cipher), curve));
            ASSERT_NO_THROW(ASSERT_TRUE(commands->authenticate(MRZ_LINE_2)));
            expectReadable();
            EXPECT_EQ(++sessions, document->pace_sessions);
        }
    }
}

TEST_F(EPassDocument, every_mapping)
{
    document->bac = false;
    int sessions  = 0;
    for (const int mapping : {1, 3, 4, 6})
    {
        const bool dh = mapping == 1 || mapping == 3;
        for (int cipher = mapping == 6 ? 2 : 1; cipher <= 4; ++cipher)
        {
            for (uint8_t parameter = dh ? 0 : 8; parameter <= (dh ? 2 : 18); ++parameter)
            {
                if (mapping == 4 && parameter == 10)
                    continue; // secp224r1
                SCOPED_TRACE(testing::Message() << "mapping " << mapping << " cipher "
                                                << cipher << " parameter " << +parameter);
                const auto suffix = "0" + std::to_string(mapping) + "0" + std::to_string(cipher);
                document->oid         = hex(PACE_OID + suffix);
                document->parameter   = parameter;
                document->card_access = tlv(0x31, pace_info(suffix, parameter));
                ASSERT_NO_THROW(ASSERT_TRUE(commands->authenticate(MRZ_LINE_2)));
                expectReadable();
                EXPECT_EQ(++sessions, document->pace_sessions);
            }
        }
    }
}

TEST_F(EPassDocument, ambiguous_domain_parameters_are_specified)
{
    document->card_access =
        tlv(0x31, concat(pace_info("0202", 13), pace_info("0201", 12)));
    ASSERT_TRUE(commands->authenticate(MRZ_LINE_2));
    EXPECT_EQ(hex("800A04007F0007020204020283010184010D"), document->last_mse);
}

TEST_F(EPassDocument, pace_with_can)
{
    document->bac = false;
    ASSERT_TRUE(commands->authenticate("", CAN));
    expectReadable();
    EXPECT_THROW(commands->authenticate("", "654321"), LibLogicalAccessException);
    EXPECT_THROW(commands->authenticate(""), LibLogicalAccessException);
}

TEST_F(EPassDocument, bac_only)
{
    document->pace = false;
    ASSERT_TRUE(commands->authenticate(MRZ_LINE_2));
    expectReadable();
    EXPECT_EQ(0, document->pace_sessions);
    EXPECT_EQ(1, document->bac_sessions);
    EXPECT_THROW(commands->authenticate("", CAN), LibLogicalAccessException);
}

TEST_F(EPassDocument, bac_replaces_unsupported_or_failed_pace)
{
    // Integrated mapping.
    document->card_access = tlv(0x31, pace_info("0402", 13));
    ASSERT_TRUE(commands->authenticate(MRZ_LINE_2));
    expectReadable();
    EXPECT_EQ(1, document->bac_sessions);

    // The chip refuses the protocol that it announces.
    document->card_access = tlv(0x31, pace_info("0203", 13));
    ASSERT_TRUE(commands->authenticate(MRZ_LINE_2));
    expectReadable();
    EXPECT_EQ(2, document->bac_sessions);
    EXPECT_EQ(0, document->pace_sessions);
}

TEST_F(EPassDocument, wrong_mrz_or_chip_token)
{
    document->bac  = false;
    auto wrong_mrz = MRZ_LINE_2;
    wrong_mrz[0]   = 'X';
    EXPECT_THROW(commands->authenticate(wrong_mrz), LibLogicalAccessException);
    document->wrong_token = true;
    EXPECT_THROW(commands->authenticate(MRZ_LINE_2), LibLogicalAccessException);
}

TEST_F(EPassDocument, authenticate_again)
{
    for (const bool pace : {true, false})
    {
        document->pace = pace;
        for (int i = 0; i < 3; ++i)
        {
            ASSERT_TRUE(commands->authenticate(MRZ_LINE_2));
            expectReadable();
        }
    }
    EXPECT_EQ(3, document->pace_sessions);
    EXPECT_EQ(3, document->bac_sessions);
}

TEST_F(EPassDocument, identity_service)
{
    document->bac    = false;
    auto access_info = std::make_shared<EPassAccessInfo>();
    access_info->can_ = CAN;
    auto service = std::dynamic_pointer_cast<EPassIdentityCardService>(
        chip->getService(CST_IDENTITY));
    ASSERT_TRUE(service != nullptr);
    service->setAccessInfo(access_info);
    EXPECT_EQ("DOE  JANE", service->getString(IdentityCardService::MetaData::NAME));
    EXPECT_EQ("T22000129", service->getString(IdentityCardService::MetaData::DOC_NO));
}

namespace
{
using ChipStatus = EPassPassiveAuthenticationResult::ChipStatus;

class EPassPassiveAuthentication : public EPassDocument
{
  protected:
    const EPassTestSigner signer;
    const ByteVector image = ByteVector(300, 0xAB);
    std::shared_ptr<EPassIdentityCardService> service;

    static ByteVector long_do(const std::string &tag, const ByteVector &value)
    {
        return concat(concat(hex(tag + "82"), {static_cast<uint8_t>(value.size() >> 8),
                                               static_cast<uint8_t>(value.size() & 0xFF)}),
                      value);
    }

    void SetUp() override
    {
        EPassDocument::SetUp();
        // Facial record header, facial information without feature, image information.
        const auto face = concat(ByteVector(14 + 20 + 12, 0), image);
        const auto info =
            long_do("7F60", concat(hex("A1088702010188020008"), long_do("5F2E", face)));
        document->files[2]  = long_do("75", long_do("7F61", concat(hex("020101"), info)));
        document->files[14] = tlv(0x6E, document->card_access);
        document->sod       = signer.sod(document->files);

        auto access_info  = std::make_shared<EPassAccessInfo>();
        access_info->mrz_ = MRZ_LINE_2;
        service           = std::dynamic_pointer_cast<EPassIdentityCardService>(
            chip->getService(CST_IDENTITY));
        service->setAccessInfo(access_info);
    }
};
}

TEST_F(EPassPassiveAuthentication, genuine_document)
{
    for (const bool pace : {true, false})
    {
        document->pace    = pace;
        const auto result = service->verifyDocument({signer.csca_der()});
        EXPECT_TRUE(result.is_authentic());
        EXPECT_TRUE(result.errors_.empty());
        EXPECT_EQ((ByteVector{1, 2, 14}), result.authentic_data_groups_);
        EXPECT_FALSE(result.is_chip_genuine());
        EXPECT_EQ(ChipStatus::NOT_VERIFIED, result.chip_status_);
        EXPECT_EQ("UT", result.signer_country_);
    }
    EXPECT_FALSE(service->isExpired());
}

TEST_F(EPassPassiveAuthentication, verified_data_is_not_read_again)
{
    ASSERT_TRUE(service->verifyDocument({signer.csca_der()}).is_authentic());
    // The chip now sends other data.
    document->files.clear();
    EXPECT_EQ("DOE  JANE", service->getString(IdentityCardService::MetaData::NAME));
    EXPECT_EQ(image, service->getData(IdentityCardService::MetaData::PICTURE));
}

TEST_F(EPassPassiveAuthentication, altered_data)
{
    for (const unsigned char number : {1, 2, 14})
    {
        SCOPED_TRACE(+number);
        const auto original = document->files[number];
        document->files[number].back() ^= 1;
        const auto result = service->verifyDocument({signer.csca_der()});
        EXPECT_FALSE(result.is_authentic());
        EXPECT_TRUE(result.signature_valid_);
        EXPECT_TRUE(result.certificate_trusted_);
        EXPECT_EQ(ByteVector{number}, result.altered_data_groups_);
        EXPECT_EQ(number != 14, result.card_access_valid_);
        document->files[number] = original;
    }
}

TEST_F(EPassPassiveAuthentication, untrusted_signer)
{
    const EPassTestSigner forger;
    document->sod     = forger.sod(document->files);
    const auto result = service->verifyDocument({signer.csca_der()});
    EXPECT_TRUE(result.signature_valid_);
    EXPECT_FALSE(result.certificate_trusted_);
    EXPECT_FALSE(result.is_authentic());

    EXPECT_FALSE(service->verifyDocumentWithMasterList("masterTest.ml").is_authentic());
    EXPECT_THROW(service->verifyDocumentWithMasterList("missing.ml"),
                 LibLogicalAccessException);
}

TEST_F(EPassPassiveAuthentication, invalid_signature)
{
    document->sod.back() ^= 1;
    const auto result = service->verifyDocument({signer.csca_der()});
    EXPECT_FALSE(result.signature_valid_);
    EXPECT_FALSE(result.certificate_trusted_);
    EXPECT_FALSE(result.is_authentic());
}

TEST_F(EPassPassiveAuthentication, altered_pace_parameters)
{
    // An additional entry, which is not in the signed EF.DG14.
    document->card_access =
        tlv(0x31, concat(pace_info("0202", 13), pace_info("0201", 13)));
    auto result = service->verifyDocument({signer.csca_der()});
    EXPECT_FALSE(result.card_access_valid_);
    EXPECT_FALSE(result.is_authentic());

    document->files.erase(14);
    result = service->verifyDocument({signer.csca_der()});
    EXPECT_FALSE(result.card_access_valid_);
    EXPECT_FALSE(result.is_authentic());
}

namespace
{
ByteVector public_key(const PKeyPtr &key)
{
    return EPassTestSigner::der(key.get(), i2d_PUBKEY);
}

const std::string CA_OID = "04007F0007020203";
const std::string PK_OID = "04007F0007020201";

class EPassChipVerification : public EPassPassiveAuthentication
{
  protected:
    /**
     * Give to the document a key for the Chip Authentication: 1 for DH, 2 for ECDH.
     */
    void setChipKey(const PKeyPtr &key, uint8_t type, uint8_t cipher,
                    const ByteVector &key_id = {}, ByteVector spki = {})
    {
        document->ca_key    = key;
        document->ca_oid    = concat(hex(CA_OID), {type, cipher});
        document->ca_key_id = key_id;
        if (spki.empty())
            spki = public_key(key);
        const auto id   = key_id.empty() ? ByteVector() : tlv(0x02, key_id);
        const auto info = concat(tlv(0x06, document->ca_oid), concat(hex("020101"), id));
        const auto pk   = concat(tlv(0x06, concat(hex(PK_OID), {type})), concat(spki, id));
        const auto pace = pace_info("0202", 13);
        document->files[14] =
            tlv(0x6E, tlv(0x31, concat(pace, concat(tlv(0x30, info), tlv(0x30, pk)))));
        sign();
    }

    void setSignatureKey(const PKeyPtr &key)
    {
        document->aa_key    = key;
        document->files[15] = tlv(0x6F, public_key(key));
        sign();
    }

    void sign() { document->sod = signer.sod(document->files); }

    EPassPassiveAuthenticationResult verify()
    {
        const auto result = service->verifyDocument({signer.csca_der()});
        for (const auto &error : result.errors_)
            std::cout << error << std::endl;
        return result;
    }
};
}

TEST_F(EPassChipVerification, chip_authentication)
{
    const auto p256 = EPassTestSigner::generate_key(); // Explicit parameters.
    const auto p521 = generate(EVP_PKEY_EC, NID_secp521r1);
    int sessions    = 0;
    for (const bool pace : {true, false})
    {
        document->pace = pace;
        for (const auto &key : {p256, p521})
        {
            for (uint8_t cipher = 1; cipher <= 4; ++cipher)
            {
                SCOPED_TRACE(+cipher);
                setChipKey(key, 2, cipher, cipher == 2 ? hex("0D") : ByteVector());
                const auto result = verify();
                EXPECT_TRUE(result.is_chip_genuine());
                EXPECT_TRUE(result.errors_.empty());
                EXPECT_EQ(++sessions, document->ca_sessions);
                // The document is still readable, with the new session.
                expectReadable();
            }
        }
    }
    EXPECT_LE(document->longest_command, 261);
}

TEST_F(EPassChipVerification, chip_authentication_without_key_agreement_template)
{
    document->ca_kat = false;
    setChipKey(EPassTestSigner::generate_key(), 2, 1);
    EXPECT_TRUE(verify().is_chip_genuine());
}

TEST_F(EPassChipVerification, chip_authentication_with_standardized_parameters)
{
    const auto key  = generate(EVP_PKEY_EC, NID_X9_62_prime256v1);
    const auto spki = TLV::parse_tlvs_der(
        TLV::parse_tlvs_der(public_key(key), true).at(0)->value(), true);
    const auto algorithm = tlv(0x30, hex("060704007F0007010202010C"));
    setChipKey(key, 2, 2, {}, tlv(0x30, concat(algorithm, spki.at(1)->compute_der())));
    EXPECT_TRUE(verify().is_chip_genuine());
}

TEST_F(EPassChipVerification, chip_authentication_with_dh)
{
    // X9.42 and PKCS#3 encodings. The keys of 2048 bits need the extended length.
    const auto dh1024 = generate(EVP_PKEY_DHX, 0, "dh_1024_160");
    const auto x942   = generate(EVP_PKEY_DHX, 0, "dh_2048_224");
    const auto pkcs3  = generate(EVP_PKEY_DH, 0, "modp_2048");
    for (const auto &key : {dh1024, x942, pkcs3})
    {
        for (const uint8_t cipher : {1, 4})
        {
            setChipKey(key, 1, cipher);
            document->longest_command = 0;
            EXPECT_TRUE(verify().is_chip_genuine());
            EXPECT_EQ(key != dh1024, document->longest_command > 261);
        }
    }
}

TEST_F(EPassChipVerification, chip_authentication_detects_copies)
{
    // The copy has the signed files, but not the private key.
    for (uint8_t cipher = 1; cipher <= 4; ++cipher)
    {
        setChipKey(EPassTestSigner::generate_key(), 2, cipher);
        document->ca_key  = EPassTestSigner::generate_key();
        const auto result = verify();
        EXPECT_TRUE(result.is_authentic());
        EXPECT_FALSE(result.is_chip_genuine());
        EXPECT_EQ(ChipStatus::FAILED, result.chip_status_);
    }
    // Or it refuses the command.
    document->ca_key.reset();
    EXPECT_EQ(ChipStatus::FAILED, verify().chip_status_);
}

TEST_F(EPassChipVerification, hidden_files_are_detected)
{
    setChipKey(EPassTestSigner::generate_key(), 2, 2);
    setSignatureKey(generate(EVP_PKEY_EC, NID_brainpoolP256r1));
    document->pace = false;
    for (const unsigned char number : {14, 15})
    {
        const auto file = document->files[number];
        document->files.erase(number);
        const auto result = verify();
        EXPECT_FALSE(result.is_chip_genuine());
        EXPECT_EQ(ChipStatus::FAILED, result.chip_status_);
        EXPECT_FALSE(result.errors_.empty());
        document->files[number] = file;
    }
    // Replaced by a key that the copy knows.
    document->ca_key.reset();
    document->aa_key    = generate(EVP_PKEY_EC, NID_brainpoolP256r1);
    document->files[15] = tlv(0x6F, public_key(document->aa_key));
    const auto result   = verify();
    EXPECT_FALSE(result.is_authentic());
    EXPECT_EQ(ChipStatus::FAILED, result.chip_status_);
}

TEST_F(EPassChipVerification, chip_of_untrusted_document)
{
    setChipKey(EPassTestSigner::generate_key(), 2, 2);
    document->sod     = EPassTestSigner().sod(document->files);
    const auto result = verify();
    EXPECT_EQ(ChipStatus::GENUINE, result.chip_status_);
    EXPECT_FALSE(result.is_chip_genuine());
}

TEST_F(EPassChipVerification, active_authentication_with_ecdsa)
{
    for (const auto curve : {NID_brainpoolP256r1, NID_secp521r1})
    {
        setSignatureKey(generate(EVP_PKEY_EC, curve));
        for (const auto digest : {EVP_sha224(), EVP_sha256(), EVP_sha384(), EVP_sha512()})
        {
            document->aa_digest = digest;
            EXPECT_TRUE(verify().is_chip_genuine());
        }
        document->aa_digest = EVP_sha1(); // Forbidden.
        EXPECT_FALSE(verify().is_chip_genuine());
    }
    document->aa_digest = EVP_sha256();
    document->aa_key    = generate(EVP_PKEY_EC, NID_secp521r1);
    EXPECT_EQ(ChipStatus::FAILED, verify().chip_status_);
}

TEST_F(EPassChipVerification, active_authentication_with_rsa)
{
    // 3DES and AES sessions do not have the same limit for the short commands.
    for (const int bits : {1024, 1792, 1848, 1856, 2048, 3072})
    {
        SCOPED_TRACE(bits);
        setSignatureKey(generate(EVP_PKEY_RSA, bits));
        for (const bool pace : {true, false})
        {
            document->pace        = pace;
            document->aa_opposite = !document->aa_opposite;
            for (const auto digest : {EVP_sha1(), EVP_sha224(), EVP_sha256(), EVP_sha512()})
            {
                document->aa_digest = digest;
                EXPECT_TRUE(verify().is_chip_genuine());
            }
        }
    }
    document->aa_key = generate(EVP_PKEY_RSA, 3072);
    EXPECT_EQ(ChipStatus::FAILED, verify().chip_status_);
}

TEST_F(EPassChipVerification, active_authentication_after_failed_chip_authentication)
{
    setSignatureKey(generate(EVP_PKEY_EC, NID_brainpoolP256r1));
    setChipKey(EPassTestSigner::generate_key(), 2, 2);
    EXPECT_TRUE(verify().is_chip_genuine());
    EXPECT_EQ(0, document->aa_signatures);

    document->ca_key = EPassTestSigner::generate_key();
    EXPECT_TRUE(verify().is_chip_genuine());
    EXPECT_EQ(1, document->aa_signatures);
    expectReadable();
}

// ICAO Doc 9303-11, appendix F. The private key is not published, hence the message
// representative of the example is signed with another key.
TEST(test_epass_active_authentication, icao_example)
{
    const auto challenge = hex("F173589974BF40C6");
    const auto message   = hex("6A9D2784A67F8E7C659973EA1AEA25D9"
                             "5B6C8F91E5002F369F0FBDCE8A3CEC19"
                             "91B543F1696546C5524CF23A5303CD6C"
                             "98599F40B79F377B5F3A1406B3B4D8F9"
                             "6784D23AA88DB7E1032A405E69325FA9"
                             "1A6E86F5C71AEA978264C4A207446DAD"
                             "4E7292E2DCDA3024B47DA8C063AA1E6D"
                             "22FBD976AB0FE73D94D2D9C6D88127BC");
    const auto key       = generate(EVP_PKEY_RSA, 1024);
    const auto authentication =
        EPassActiveAuthentication::create(tlv(0x6F, public_key(key)));
    ASSERT_TRUE(authentication != nullptr);
    EXPECT_EQ(128, authentication->get_signature_size());

    const auto signature = FakeDocument::rsa_raw(key, message);
    EXPECT_TRUE(authentication->verify(challenge, signature));
    EXPECT_FALSE(authentication->verify(hex("F173589974BF40C7"), signature));
    EXPECT_FALSE(authentication->verify(challenge, {}));
    EXPECT_FALSE(authentication->verify(challenge, ByteVector(128, 0)));

    // Another header, hash or trailer.
    for (const size_t index : {0, 1, 110, 127})
    {
        auto altered = message;
        altered[index] ^= 0x10;
        EXPECT_FALSE(
            authentication->verify(challenge, FakeDocument::rsa_raw(key, altered)));
    }
}

TEST(test_epass_active_authentication, unsupported_or_invalid_keys)
{
    EXPECT_THROW(EPassActiveAuthentication::create(hex("6F023000")), LibLogicalAccessException);
    EXPECT_THROW(EPassActiveAuthentication::create({}), LibLogicalAccessException);
    EXPECT_THROW(EPassChipAuthentication::create(hex("6F023100")), LibLogicalAccessException);
    EXPECT_TRUE(EPassChipAuthentication::create(hex("6E023100")) == nullptr);
    const auto dh = generate(EVP_PKEY_DHX, 0, "dh_1024_160");
    EXPECT_TRUE(EPassActiveAuthentication::create(tlv(0x6F, public_key(dh))) == nullptr);
}

namespace
{
class EPassChipMapping : public EPassChipVerification
{
  protected:
    PKeyPtr key = EPassTestSigner::generate_key();

    void SetUp() override
    {
        EPassChipVerification::SetUp();
        document->bac         = false;
        document->oid         = hex(PACE_OID + "0602");
        document->card_access = tlv(0x31, pace_info("0602", 13));
        document->cam_key     = key;
        // With this protocol, EF.DG14 is optional.
        document->files.erase(14);
        sign();
        document->card_security = signer.card_security(infos(key));
    }

    ByteVector infos(const PKeyPtr &static_key, const std::string &key_id = "02010D") const
    {
        const auto spki = TLV::parse_tlvs_der(
            TLV::parse_tlvs_der(public_key(static_key), true).at(0)->value(), true);
        const auto algorithm = tlv(0x30, hex("060704007F0007010202010D"));
        const auto encoded = tlv(0x30, concat(algorithm, spki.at(1)->compute_der()));
        const auto info    = tlv(0x30, concat(concat(tlv(0x06, hex(PK_OID + "02")), encoded),
                                              hex(key_id)));
        return tlv(0x31, concat(pace_info("0602", 13), info));
    }

    void expectFailure(bool card_access_valid)
    {
        const auto result = verify();
        EXPECT_EQ(card_access_valid, result.card_access_valid_);
        EXPECT_EQ(ChipStatus::FAILED, result.chip_status_);
        EXPECT_FALSE(result.is_chip_genuine());
        EXPECT_FALSE(result.errors_.empty());
    }
};
}

TEST_F(EPassChipMapping, genuine_chip)
{
    const auto result = verify();
    EXPECT_TRUE(result.is_chip_genuine());
    EXPECT_TRUE(result.errors_.empty());
    expectReadable();
}

TEST_F(EPassChipMapping, copies_are_detected)
{
    document->cam_key = EPassTestSigner::generate_key();
    expectFailure(true);

    document->cam_key = key;
    for (const auto &data : {ByteVector(32, 0), ByteVector(32, 0xFF), ByteVector(32, 0x11)})
    {
        document->chip_data = data;
        expectFailure(true);
    }
}

TEST_F(EPassChipMapping, missing_chip_data)
{
    document->cam_key.reset();
    expectFailure(true);
}

TEST_F(EPassChipMapping, untrusted_card_security)
{
    document->card_security.clear();
    expectFailure(false);

    document->card_security = EPassTestSigner().card_security(infos(key));
    expectFailure(false);

    document->card_security = signer.card_security(infos(key));
    document->card_security.back() ^= 1;
    expectFailure(false);

    // The key of other domain parameters.
    document->card_security = signer.card_security(infos(key, "02010C"));
    expectFailure(true);

    // Signed by another trusted country.
    const EPassTestSigner other("XX");
    document->card_security = other.card_security(infos(key));
    const auto result = service->verifyDocument({signer.csca_der(), other.csca_der()});
    EXPECT_EQ(ChipStatus::FAILED, result.chip_status_);
}

TEST_F(EPassChipMapping, does_not_hide_the_failure_of_another_protocol)
{
    // The data of a document, with the chip of another genuine one.
    setSignatureKey(generate(EVP_PKEY_EC, NID_brainpoolP256r1));
    const auto genuine = verify();
    EXPECT_TRUE(genuine.is_chip_genuine());
    EXPECT_TRUE(genuine.errors_.empty());
    EXPECT_EQ(1, document->aa_signatures);

    document->aa_key = generate(EVP_PKEY_EC, NID_brainpoolP256r1);
    EXPECT_EQ(ChipStatus::FAILED, verify().chip_status_);

    document->files.erase(15);
    EXPECT_EQ(ChipStatus::FAILED, verify().chip_status_);
}

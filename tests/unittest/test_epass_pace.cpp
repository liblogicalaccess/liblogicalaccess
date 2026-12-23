/**
 * Host side PACE and secure messaging of the electronic documents, without a card:
 * - the worked example of ICAO Doc 9303-11, appendix G.1,
 * - AES secure messaging, with reference values computed with the OpenSSL command line,
 * - full reads of a simulated document.
 */

#include "epass_test_signer.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/epass/epassaccessinfo.hpp>
#include <logicalaccess/plugins/cards/epass/epasschip.hpp>
#include <logicalaccess/plugins/cards/epass/epasscrypto.hpp>
#include <logicalaccess/plugins/cards/epass/epassidentitycardservice.hpp>
#include <logicalaccess/plugins/cards/epass/epasspace.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/epassiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>
#include <logicalaccess/tlv.hpp>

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
        const auto objects =
            TLV::parse_tlvs_der(ByteVector(command.begin() + 5, command.end() - 1), true);
        const ByteVector header(command.begin(), command.begin() + 4);
        ByteVector M = concat(ssc_, ISO24727Crypto::pad(header, cipher->getBlockSize()));
        ByteVector plain(command.begin(), command.begin() + 4);
        plain[0] &= 0xF3;
        ByteVector le;
        for (const auto &object : objects)
        {
            if (object->tag() == 0x8E)
            {
                EXPECT_EQ(mac(cipher, ks_mac, M), object->value());
                break;
            }
            M = concat(M, tlv(object->tag(), object->value()));
            if (object->tag() == 0x97)
                le = object->value();
            if (object->tag() == 0x87)
            {
                auto data = object->value();
                data.erase(data.begin());
                cipher->decipher(data, data, ks_enc, iv(cipher, ks_enc));
                data = ISO24727Crypto::unpad(data);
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
        const ByteVector data = apdu.size() > 5
                                    ? ByteVector(apdu.begin() + 5, apdu.begin() + 5 + apdu[4])
                                    : ByteVector();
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
        case 0x22: return mse(data);
        case 0x86: return general_authenticate(apdu[0], data);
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

    ByteVector general_authenticate(uint8_t cla, const ByteVector &data)
    {
        const auto objects =
            TLV::parse_tlvs_der(TLV::parse_tlvs_der(data, true).at(0)->value(), true);
        ByteVector answer;
        if (objects.empty())
        {
            const auto nonce = hex("95A3A016522EE98D01E76CB6B98B42C3");
            chip_->set_encrypted_nonce(nonce);
            answer = tlv(0x80, nonce);
        }
        else if (objects[0]->tag() == 0x81)
        {
            answer = tlv(0x82, chip_->generate_mapping_key());
            chip_->map_nonce(objects[0]->value());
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
    ByteVector file_;
    std::unique_ptr<EPassPACE> chip_;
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

    EXPECT_EQ(nullptr, EPassPACE::select_info({infos[0], infos[4]}));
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
              pace.generate_mapping_key(hex(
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

TEST(test_epass_pace, invalid_chip_data_is_rejected)
{
    const auto info = EPassPACE::parse_card_access(tlv(0x31, pace_info("0202", 13))).at(0);
    EPassPACE pace(info, EPassPACE::encode_can(CAN));
    EXPECT_THROW(pace.set_encrypted_nonce(hex("0102")), LibLogicalAccessException);
    EXPECT_THROW(pace.map_nonce(hex(CHIP_MAP_KEY)), LibLogicalAccessException);
    pace.set_encrypted_nonce(ByteVector(16, 1));
    const auto own = pace.generate_mapping_key();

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
        EXPECT_EQ(pace ? (ByteVector{1, 2, 14}) : (ByteVector{1, 2}),
                  result.authentic_data_groups_);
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

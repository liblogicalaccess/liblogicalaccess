/**
 * NTAG X DNA, with a simulated card for the SIGMA-I authentication: no real one was available,
 * and NXP doesn't publish an example of the exchange. The simulated card has its own
 * implementation, on OpenSSL, of what the middleware of NXP does.
 */

#include "scripted_card.hpp"

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/securedynamicmessaging.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntagxdnachip.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/ntagxdnaiso7816commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/cardprobes/pcsccardprobe.hpp>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/params.h>
#include <openssl/sha.h>
#include <openssl/x509v3.h>

#include <memory>

using namespace logicalaccess;

namespace
{
constexpr auto CURVE = CurveID::NIST_P256;

ByteVector hex(const std::string &text)
{
    return BufferHelper::fromHexString(text);
}

ByteVector operator+(ByteVector left, const ByteVector &right)
{
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

ByteVector tlv(unsigned char tag, const ByteVector &value)
{
    ByteVector header = {tag};
    if (value.size() > 0xFF)
        header.insert(header.end(), {0x82, static_cast<unsigned char>(value.size() >> 8)});
    else if (value.size() > 0x7F)
        header.push_back(0x81);
    header.push_back(static_cast<unsigned char>(value.size() & 0xFF));
    return header + value;
}

ByteVector sha256(const ByteVector &data)
{
    ByteVector hash(32);
    SHA256(data.data(), data.size(), hash.data());
    return hash;
}

ByteVector cmac(const ByteVector &key, const ByteVector &data)
{
    const std::unique_ptr<EVP_MAC, decltype(&EVP_MAC_free)> mac(
        EVP_MAC_fetch(nullptr, "CMAC", nullptr), &EVP_MAC_free);
    const std::unique_ptr<EVP_MAC_CTX, decltype(&EVP_MAC_CTX_free)> context(
        EVP_MAC_CTX_new(mac.get()), &EVP_MAC_CTX_free);
    char cipher[]       = "AES-128-CBC";
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_CIPHER, cipher, 0),
        OSSL_PARAM_construct_end()};
    ByteVector result(16);
    size_t length = 0;
    EXPECT_EQ(1, EVP_MAC_init(context.get(), key.data(), key.size(), params));
    EXPECT_EQ(1, EVP_MAC_update(context.get(), data.data(), data.size()));
    EXPECT_EQ(1, EVP_MAC_final(context.get(), result.data(), &length, result.size()));
    return result;
}

/// A certificate and its private key.
struct Identity
{
    ECKeyPair keys;
    ByteVector certificate;
    std::shared_ptr<EVP_PKEY> key;
    std::shared_ptr<X509> x509;
};

std::shared_ptr<EVP_PKEY> toOpenSSL(const ECKeyPair &keys)
{
    ByteVector point = encodeECPoint(CURVE, keys.publicKey);
    ByteVector secret(keys.privateKey.rbegin(), keys.privateKey.rend()); // Native order
    char group[]        = "prime256v1";
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, group, 0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, point.data(), point.size()),
        OSSL_PARAM_construct_BN(OSSL_PKEY_PARAM_PRIV_KEY, secret.data(), secret.size()),
        OSSL_PARAM_construct_end()};
    EVP_PKEY *key         = nullptr;
    EVP_PKEY_CTX *context = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);
    EXPECT_EQ(1, EVP_PKEY_fromdata_init(context));
    EXPECT_EQ(1, EVP_PKEY_fromdata(context, &key, EVP_PKEY_KEYPAIR, params));
    EVP_PKEY_CTX_free(context);
    return {key, &EVP_PKEY_free};
}

/// Without issuer, the certificate signs itself.
Identity createIdentity(const std::string &name, bool authority, const Identity *issuer,
                        long validity = 3600)
{
    Identity identity;
    identity.keys = generateECKeyPair(CURVE);
    identity.key  = toOpenSSL(identity.keys);
    identity.x509.reset(X509_new(), &X509_free);
    X509 *x509 = identity.x509.get();
    X509_set_version(x509, 2);
    static long serial = 0;
    ASN1_INTEGER_set(X509_get_serialNumber(x509), ++serial);
    X509_gmtime_adj(X509_getm_notBefore(x509), -7200);
    X509_gmtime_adj(X509_getm_notAfter(x509), validity);
    X509_set_pubkey(x509, identity.key.get());
    X509_NAME_add_entry_by_txt(X509_get_subject_name(x509), "CN", MBSTRING_ASC,
                               reinterpret_cast<const unsigned char *>(name.c_str()), -1, -1, 0);
    X509_set_issuer_name(x509, X509_get_subject_name(issuer ? issuer->x509.get() : x509));
    if (authority)
    {
        X509_EXTENSION *extension =
            X509V3_EXT_conf_nid(nullptr, nullptr, NID_basic_constraints, "critical,CA:TRUE");
        X509_add_ext(x509, extension, -1);
        X509_EXTENSION_free(extension);
    }
    EXPECT_LT(0, X509_sign(x509, issuer ? issuer->key.get() : identity.key.get(), EVP_sha256()));
    identity.certificate.resize(i2d_X509(x509, nullptr));
    unsigned char *output = identity.certificate.data();
    i2d_X509(x509, &output);
    return identity;
}

/// The card, as responder.
class SigmaICard : public ISO7816ReaderCardAdapter
{
  public:
    std::vector<ByteVector> certificates;  ///< The one of the card, then its parents
    ByteVector privateKey;                 ///< Of the first certificate
    std::vector<int> requests = {0};       ///< The certificates that the card asks to the reader
    std::vector<ByteVector> received;      ///< The certificates of the reader
    ByteVector readerPoint;                ///< Of the certificate of the reader, 04h x y
    bool wrongSignature = false;
    ByteVector encKey, macKey;
    std::vector<ByteVector> commands;

    ByteVector sendCommand(const ByteVector &command, long) override
    {
        commands.push_back(command);
        EXPECT_EQ(hex("00860102"), ByteVector(command.begin(), command.begin() + 4));
        const bool extended = command[4] == 0;
        const size_t length = extended ? command[5] << 8 | command[6] : command[4];
        const size_t start  = extended ? 7 : 5;
        EXPECT_EQ(start + length + (extended ? 2 : 1), command.size());
        const ByteVector message(command.begin() + start, command.begin() + start + length);
        return answer(message) + hex("9000");
    }

  private:
    ByteVector answer(const ByteVector &message)
    {
        switch (message[0])
        {
        case 0xA0: return start(message);
        case 0xA2:
        {
            EXPECT_EQ(hex("A20C870A"), ByteVector(message.begin(), message.begin() + 4));
            const ByteVector request = decrypt(ByteVector(message.begin() + 4, message.end()));
            EXPECT_EQ(2u, request.size());
            EXPECT_EQ(0, request[1]);
            const size_t level = request[0] - 0x80;
            // A card without this certificate would answer an error.
            const ByteVector &certificate = certificates.at((std::min)(level, certificates.size() - 1));
            return tlv(0xB3, encrypt(ByteVector{0x7F} + tlv(0x21, certificate)));
        }
        case 0xA1:
            EXPECT_EQ(hex("A16A8768"), ByteVector(message.begin(), message.begin() + 4));
            proof_ = decrypt(ByteVector(message.begin() + 4, message.end()));
            return requestOrAccept();
        case 0xA3:
        {
            const size_t start = message[1] == 0x82 ? 4 : message[1] == 0x81 ? 3 : 2;
            const ByteVector data = decrypt(ByteVector(message.begin() + start, message.end()));
            EXPECT_EQ(hex("7F2182"), ByteVector(data.begin(), data.begin() + 3));
            received.emplace_back(data.begin() + 5, data.end());
            return requestOrAccept();
        }
        default: ADD_FAILURE() << "Unexpected message"; return {};
        }
    }

    ByteVector start(const ByteVector &message)
    {
        EXPECT_EQ(hex("A046830101864104"), ByteVector(message.begin(), message.begin() + 8));
        const ByteVector readerPublic(message.begin() + 8, message.end());
        const auto ephemeral = generateECKeyPair(CURVE);
        const ByteVector point = encodeECPoint(CURVE, ephemeral.publicKey);
        const ByteVector cardPublic(point.begin() + 1, point.end());
        const ByteVector secret = deriveECDHSharedSecret(
            CURVE, ephemeral.privateKey, decodeECPoint(CURVE, ByteVector{4} + readerPublic));
        ByteVector key = sha256(secret + readerPublic + cardPublic);
        key.resize(16);
        // [1] || label || 00 || context || [length in bits], padded
        sigmaEncKey_ = cmac(key, hex("00014B5F6531005349474D412D490080"));
        sigmaMacKey_ = cmac(key, hex("00014B5F6D31005349474D412D490080"));
        nonce_       = cmac(key, hex("000149565F6531004956730068000000"));
        encKey       = cmac(key, hex("00014B5F653200455632008000000000"));
        macKey       = cmac(key, hex("00014B5F6D3200455632008000000000"));
        nonce_.resize(13);

        const ByteVector hash = sha256(certificates.front());
        auto signature        = signECDSA(
            CURVE, privateKey,
            hex("010101") + readerPublic + cardPublic + cmac(sigmaMacKey_, ByteVector{1} + hash));
        if (wrongSignature)
            signature.s[31] ^= 1;
        readerSignedData_ = hex("020101") + cardPublic + readerPublic;
        return tlv(0xB1, hex("830101") + tlv(0x86, point) +
                             tlv(0x87, encrypt(hash + signature.r + signature.s)));
    }

    ByteVector requestOrAccept()
    {
        if (received.size() < requests.size())
        {
            const auto level = static_cast<unsigned char>(0x80 + requests[received.size()]);
            return tlv(0xB2, tlv(0x87, encrypt({level, 0x00})));
        }
        const ByteVector hash(proof_.begin(), proof_.begin() + 32);
        EXPECT_EQ(sha256(received.front()), hash);
        const ECDSASignature signature = {ByteVector(proof_.begin() + 32, proof_.begin() + 64),
                                                ByteVector(proof_.begin() + 64, proof_.end())};
        const unsigned char *input = received.front().data();
        const std::unique_ptr<X509, decltype(&X509_free)> x509(
            d2i_X509(nullptr, &input, static_cast<long>(received.front().size())), &X509_free);
        const PublicKey key(X509_get_pubkey(x509.get()));
        EXPECT_TRUE(verifyECDSA(
            CURVE, key, readerSignedData_ + cmac(sigmaMacKey_, ByteVector{2} + hash), signature));
        return hex("B400");
    }

    ByteVector crypt(const ByteVector &data, ByteVector &tag, bool encrypting)
    {
        const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(
            EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
        EVP_CipherInit_ex(context.get(), EVP_aes_128_ccm(), nullptr, nullptr, nullptr, encrypting);
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_CCM_SET_IVLEN, 13, nullptr);
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_CCM_SET_TAG, 8,
                            encrypting ? nullptr : tag.data());
        EVP_CipherInit_ex(context.get(), nullptr, nullptr, sigmaEncKey_.data(), nonce_.data(),
                          encrypting);
        int length = 0;
        ByteVector result(data.size());
        EXPECT_EQ(1, EVP_CipherUpdate(context.get(), result.data(), &length, data.data(),
                                      static_cast<int>(data.size())));
        if (encrypting)
            EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_CCM_GET_TAG, 8, tag.data());
        // Enough for a test: less than 256 messages, but the last byte can overflow
        for (size_t i = nonce_.size(); i-- > 0 && ++nonce_[i] == 0;)
            ;
        return result;
    }

    ByteVector encrypt(const ByteVector &data)
    {
        ByteVector tag(8);
        const ByteVector result = crypt(data, tag, true);
        return result + tag;
    }

    ByteVector decrypt(const ByteVector &data)
    {
        ByteVector tag(data.end() - 8, data.end());
        return crypt(ByteVector(data.begin(), data.end() - 8), tag, false);
    }

    ByteVector sigmaEncKey_, sigmaMacKey_, nonce_, readerSignedData_, proof_;
};

class SigmaI : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        card_->setResultChecker(std::make_shared<DESFireISO7816ResultChecker>());
        commands_->setReaderCardAdapter(card_);
        commands_->setChip(chip_);
        chip_->setCommands(commands_);

        card_->certificates = {device_.certificate, deviceParent_.certificate};
        card_->privateKey   = device_.keys.privateKey;

        parameters_.privateKey            = reader_.keys.privateKey;
        parameters_.certificates          = {reader_.certificate, readerParent_.certificate};
        parameters_.trustedCertificates   = {deviceRoot_.certificate};
        parameters_.certificateRepository = 2;
    }

    std::shared_ptr<DESFireEV2Crypto> crypto()
    {
        return std::dynamic_pointer_cast<DESFireEV2Crypto>(chip_->getCrypto());
    }

    void expectRefused()
    {
        EXPECT_THROW(commands_->authenticateSigmaI(parameters_), LibLogicalAccessException);
        EXPECT_NE(CM_EV2, crypto()->d_auth_method);
        // Nothing about the reader is given to a card that isn't trusted.
        EXPECT_TRUE(card_->received.empty());
    }

    Identity deviceRoot_   = createIdentity("Card root", true, nullptr);
    Identity deviceParent_ = createIdentity("Card parent", true, &deviceRoot_);
    Identity device_       = createIdentity("Card", false, &deviceParent_);
    Identity readerRoot_   = createIdentity("Reader root", true, nullptr);
    Identity readerParent_ = createIdentity("Reader parent", true, &readerRoot_);
    Identity reader_       = createIdentity("Reader", false, &readerParent_);

    std::shared_ptr<NTAGXDNAChip> chip_ = std::make_shared<NTAGXDNAChip>();
    std::shared_ptr<NTAGXDNAISO7816Commands> commands_ =
        std::make_shared<NTAGXDNAISO7816Commands>();
    std::shared_ptr<SigmaICard> card_ = std::make_shared<SigmaICard>();
    SigmaIParameters parameters_;
};
}

TEST_F(SigmaI, AuthenticatesBothSides)
{
    EXPECT_EQ(device_.certificate, commands_->authenticateSigmaI(parameters_));
    EXPECT_EQ(CM_EV2, crypto()->d_auth_method);
    EXPECT_EQ(card_->encKey, crypto()->d_sessionKey);
    EXPECT_EQ(card_->macKey, crypto()->d_macSessionKey);
    EXPECT_EQ(0, crypto()->getCmdCtr());
    EXPECT_EQ(std::vector<ByteVector>{reader_.certificate}, card_->received);
    // Its key, 2 certificate requests, its proof and its certificate
    EXPECT_EQ(5u, card_->commands.size());
}

TEST_F(SigmaI, SendsTheParentCertificateIfRequested)
{
    card_->requests = {0, 1};
    commands_->authenticateSigmaI(parameters_);
    EXPECT_EQ((std::vector<ByteVector>{reader_.certificate, readerParent_.certificate}),
              card_->received);
}

TEST_F(SigmaI, FailsIfTheCardWantsAnUnknownParent)
{
    card_->requests = {0, 1, 2};
    EXPECT_THROW(commands_->authenticateSigmaI(parameters_), LibLogicalAccessException);
    EXPECT_NE(CM_EV2, crypto()->d_auth_method);
}

TEST_F(SigmaI, TrustsAParentThatIsNotARoot)
{
    parameters_.trustedCertificates = {deviceParent_.certificate};
    commands_->authenticateSigmaI(parameters_);
    EXPECT_EQ(4u, card_->commands.size());
}

TEST_F(SigmaI, RefusesACardOfAnotherAuthority)
{
    parameters_.trustedCertificates = {readerRoot_.certificate};
    expectRefused();
}

TEST_F(SigmaI, RefusesAnExpiredCertificate)
{
    const Identity expired = createIdentity("Expired", false, &deviceParent_, -60);
    card_->certificates    = {expired.certificate, deviceParent_.certificate};
    card_->privateKey      = expired.keys.privateKey;
    expectRefused();
}

TEST_F(SigmaI, RefusesACopiedCertificate)
{
    // The certificate is genuine, but the card doesn't have its private key.
    card_->privateKey = generateECKeyPair(CURVE).privateKey;
    expectRefused();
}

TEST_F(SigmaI, RefusesAWrongSignature)
{
    card_->wrongSignature = true;
    expectRefused();
}

TEST_F(SigmaI, RequiresCertificates)
{
    parameters_.trustedCertificates.clear();
    EXPECT_THROW(commands_->authenticateSigmaI(parameters_), LibLogicalAccessException);
    EXPECT_TRUE(card_->commands.empty());
}

namespace
{
/// Without authentication, so that the commands are in clear.
struct NTAGXDNA : ::testing::Test
{
    void SetUp() override
    {
        card_->setResultChecker(std::make_shared<DESFireISO7816ResultChecker>());
        commands_->setReaderCardAdapter(card_);
        commands_->setChip(chip_);
        chip_->setCommands(commands_);
    }

    std::shared_ptr<NTAGXDNAChip> chip_ = std::make_shared<NTAGXDNAChip>();
    std::shared_ptr<NTAGXDNAISO7816Commands> commands_ =
        std::make_shared<NTAGXDNAISO7816Commands>();
    std::shared_ptr<ScriptedCard> card_ = std::make_shared<ScriptedCard>();
};
}

TEST_F(NTAGXDNA, IsDetectedByItsVersion)
{
    PCSCCardProbe::DESFireVersionInfo version;
    version.hardwareType         = 0x04;
    version.hardwareSubtype      = 0x41;
    version.hardwareMajorVersion = 0xA0;
    version.hardwareStorageSize  = 0x1C;
    EXPECT_EQ("NTAGXDNA", PCSCCardProbe::desfire_card_type(version));
}

TEST_F(NTAGXDNA, ReadsALongIdentifier)
{
    card_->expect("9060000000", "0404410001" "1C20" "91AF");
    card_->expect("90AF000000", "0404010001" "1C20" "91AF");
    card_->expect("90AF000000", "000A0102030405060708090A" "1112131415" "5226" "9100");
    const auto version = commands_->getVersion();
    EXPECT_EQ(0x1C, version.hardware.storageSize);
    EXPECT_EQ(hex("0102030405060708090A"), version.manufacturing.uid);
    EXPECT_EQ(hex("1112131415"), version.manufacturing.batchNo);
    EXPECT_EQ(0x26, version.manufacturing.yearProd);
}

TEST_F(NTAGXDNA, UsesCounterFiles)
{
    card_->expect("90D000000805" "00" "3012" "04030201" "00", "9100");
    commands_->createCounterFile(5, CM_PLAIN, {AR_KEY1, AR_KEY2, AR_KEY3, AR_KEY0}, 0x01020304);
    card_->expect("90F600000105" "00", "04030201" "9100");
    EXPECT_EQ(0x01020304u, commands_->getCounter(5, CM_PLAIN));
    card_->expect("90F800000505" "02000000" "00", "9100");
    commands_->incrementCounter(5, 2, CM_PLAIN);
}

TEST_F(NTAGXDNA, CreatesAKeyThatSignsTheUrl)
{
    const auto keys        = generateECKeyPair(CURVE);
    const ByteVector point = encodeECPoint(CURVE, keys.publicKey);
    card_->expect("904600000A" "02" "00" "0C" "2000" "30" "00000000" "00",
                  BufferHelper::getHex(point) + "9100");
    EXPECT_EQ(point, commands_->manageKeyPair(2, DUOXManageKeyPairOption::GenerateKeyPair, CURVE,
                                              NTAGXDNA_KEY_SDM, 0x30));

    SDMUriParameters parameters;
    parameters.uid          = "u";
    parameters.piccData     = "";
    parameters.readCounter  = "c";
    parameters.mac          = "s";
    parameters.signatureKey = AR_KEY2;
    const SDMUri sdm = SecureDynamicMessaging::createUri("https://example.com/", parameters);
    EXPECT_EQ(AR_NEVER, sdm.configuration.fileReadKey);
    EXPECT_EQ(AR_KEY2, sdm.configuration.signatureKey);

    // What the card does when it is read
    std::string uri        = sdm.uri;
    const auto fill        = [&uri](unsigned int offset, const std::string &value) {
        uri.replace(offset - SecureDynamicMessaging::NDEF_URI_OFFSET, value.size(), value);
    };
    fill(sdm.configuration.uidOffset, "04010203040506");
    fill(sdm.configuration.readCounterOffset, "00012A");
    const auto signature = signECDSA(
        CURVE, keys.privateKey,
        ByteVector(uri.begin(), uri.begin() + sdm.configuration.macOffset -
                                    SecureDynamicMessaging::NDEF_URI_OFFSET));
    fill(sdm.configuration.macOffset, BufferHelper::getHex(signature.r + signature.s));
    EXPECT_EQ(sdm.uri.size(), uri.size());

    SDMPICCData data;
    EXPECT_TRUE(SecureDynamicMessaging::verifySignedUri(uri, parameters, nullptr, CURVE, point,
                                                        data));
    EXPECT_EQ(hex("04010203040506"), data.uid);
    EXPECT_EQ(0x12Au, data.readCounter);

    fill(sdm.configuration.readCounterOffset, "00012B");
    EXPECT_FALSE(SecureDynamicMessaging::verifySignedUri(uri, parameters, nullptr, CURVE, point,
                                                         data));
}

TEST_F(NTAGXDNA, RefusesWhatTheCardDoesNotHave)
{
    EXPECT_THROW(commands_->setStrongBackModulation(true), LibLogicalAccessException);
    EXPECT_THROW(commands_->performECCOriginalityCheck(), LibLogicalAccessException);
    EXPECT_THROW(commands_->setFailedAuthenticationLimit(true, 1, 1), LibLogicalAccessException);
}

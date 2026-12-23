#include "fake_datatransport.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivverifier.hpp>
#include <logicalaccess/plugins/cards/twic/twicaccesscontrolcardservice.hpp>
#include <logicalaccess/plugins/cards/twic/twicchip.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/twiciso7816commands.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <map>
#include <memory>
#include <stdexcept>

#include <openssl/cms.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509v3.h>

using namespace logicalaccess;

namespace
{
const ByteVector FASCN = {0xD0, 0x43, 0x94, 0x58, 0x21, 0x0C, 0x2C, 0x19, 0xA0,
                          0x84, 0x6D, 0x83, 0x68, 0x5A, 0x10, 0x82, 0x10, 0x8C,
                          0xE7, 0x39, 0x84, 0x10, 0x8C, 0xA3, 0xFC};
const ByteVector TWIC_AID = {0xA0, 0, 0, 0x03, 0x67, 0x20, 0, 0, 0x01};
const ByteVector PIV_AID  = {0xA0, 0, 0, 0x03, 0x08, 0, 0, 0x10, 0};
const int DAY             = 86400;
const auto NOW            = std::chrono::system_clock::now();

using EvpKeyPtr  = std::shared_ptr<EVP_PKEY>;
using CertPtr = std::shared_ptr<X509>;

void check(bool ok)
{
    if (!ok)
        throw std::runtime_error("Test issuer failure.");
}

template <typename T, typename Encode>
ByteVector der(T *object, Encode encode)
{
    unsigned char *data = nullptr;
    const int size      = encode(object, &data);
    check(size > 0);
    ByteVector result(data, data + size);
    OPENSSL_free(data);
    return result;
}

ByteVector tlv(uint8_t tag, const ByteVector &value)
{
    TLV object(tag);
    object.value(value);
    return object.compute_der();
}

ByteVector operator+(ByteVector a, const ByteVector &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

std::string date(int days)
{
    const std::time_t time = std::chrono::system_clock::to_time_t(NOW) + days * DAY;
    char text[9]           = {};
    std::strftime(text, sizeof(text), "%Y%m%d", std::gmtime(&time));
    return text;
}

/// Keys are reused because the generation of RSA ones is slow.
EvpKeyPtr key(const std::string &type, int index = 0)
{
    static std::map<std::pair<std::string, int>, EvpKeyPtr> keys;
    auto &result = keys[{type, index}];
    if (!result)
    {
        if (type.compare(0, 3, "RSA") == 0)
            result.reset(EVP_RSA_gen(std::stoi(type.substr(3))), EVP_PKEY_free);
        else
            result.reset(EVP_EC_gen(type.c_str()), EVP_PKEY_free);
        check(result != nullptr);
    }
    return result;
}

struct CertificateOptions
{
    bool authority     = false;
    std::string usage  = ""; // Extended key usage
    ByteVector fascn;
    int firstDay = -10;
    int lastDay  = 100;
};

CertPtr certificate(const EvpKeyPtr &subjectKey, const EvpKeyPtr &issuerKey, X509 *issuer,
                    const CertificateOptions &options)
{
    CertPtr cert(X509_new(), X509_free);
    X509_set_version(cert.get(), 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), options.firstDay * DAY);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), options.lastDay * DAY);
    X509_NAME_add_entry_by_txt(
        X509_get_subject_name(cert.get()), "CN", MBSTRING_ASC,
        reinterpret_cast<const unsigned char *>(options.authority ? "CA" : "Subject"), -1, -1, 0);
    X509 *parent = issuer ? issuer : cert.get();
    X509_set_issuer_name(cert.get(), X509_get_subject_name(parent));
    X509_set_pubkey(cert.get(), subjectKey.get());

    const auto extension = [&](int nid, const std::string &value) {
        X509V3_CTX ctx;
        X509V3_set_ctx(&ctx, parent, cert.get(), nullptr, nullptr, 0);
        std::shared_ptr<X509_EXTENSION> ext(X509V3_EXT_conf_nid(nullptr, &ctx, nid, value.c_str()),
                                            X509_EXTENSION_free);
        check(ext && X509_add_ext(cert.get(), ext.get(), -1) == 1);
    };
    if (options.authority)
        extension(NID_basic_constraints, "critical,CA:TRUE");
    extension(NID_key_usage, options.authority ? "critical,keyCertSign" : "critical,digitalSignature");
    if (!options.usage.empty())
        extension(NID_ext_key_usage, "critical," + options.usage);
    if (!options.fascn.empty())
    {
        std::shared_ptr<GENERAL_NAMES> names(GENERAL_NAMES_new(), GENERAL_NAMES_free);
        GENERAL_NAME *name       = GENERAL_NAME_new();
        ASN1_TYPE *value         = ASN1_TYPE_new();
        ASN1_OCTET_STRING *bytes = ASN1_OCTET_STRING_new();
        ASN1_OCTET_STRING_set(bytes, options.fascn.data(), static_cast<int>(options.fascn.size()));
        ASN1_TYPE_set(value, V_ASN1_OCTET_STRING, bytes);
        check(GENERAL_NAME_set0_othername(name, OBJ_txt2obj("2.16.840.1.101.3.6.6", 1), value) == 1 &&
              sk_GENERAL_NAME_push(names.get(), name) == 1 &&
              X509_add1_ext_i2d(cert.get(), NID_subject_alt_name, names.get(), 0, 0) == 1);
    }
    check(X509_sign(cert.get(), issuerKey.get(), EVP_sha256()) > 0);
    return cert;
}

ByteVector sign(const ByteVector &content, const CertPtr &signer, const EvpKeyPtr &signerKey,
                const char *type = "2.16.840.1.101.3.6.1", bool detached = true)
{
    std::shared_ptr<BIO> bio(BIO_new_mem_buf(content.data(), static_cast<int>(content.size())),
                             BIO_free);
    const unsigned int flags = CMS_BINARY | CMS_PARTIAL | (detached ? CMS_DETACHED : 0);
    std::shared_ptr<CMS_ContentInfo> cms(CMS_sign(nullptr, nullptr, nullptr, nullptr, flags),
                                         CMS_ContentInfo_free);
    std::shared_ptr<ASN1_OBJECT> oid(OBJ_txt2obj(type, 1), ASN1_OBJECT_free);
    check(cms && CMS_set1_eContentType(cms.get(), oid.get()) == 1 &&
          CMS_add1_signer(cms.get(), signer.get(), signerKey.get(), EVP_sha384(), flags) &&
          CMS_final(cms.get(), bio.get(), nullptr, flags) == 1);
    return der(cms.get(), i2d_CMS_ContentInfo);
}

/// Everything which makes a card. Tests alter it before issuing the card.
struct Issuer
{
    explicit Issuer(const std::string &type = "P-384")
        : authorityKey(key(type, 0))
        , signerKey(key(type, 1))
        , cardKey(key(type, 2))
    {
        CertificateOptions options;
        options.authority = true;
        authority         = certificate(authorityKey, authorityKey, nullptr, options);
        options           = {};
        options.usage     = "2.16.840.1.101.3.6.7";
        setSigner(options);
        options       = {};
        options.usage = "2.16.840.1.101.3.6.8";
        options.fascn = FASCN;
        setCard(options);
    }

    void setSigner(const CertificateOptions &options)
    {
        signer = certificate(signerKey, authorityKey, authority.get(), options);
    }
    void setCard(const CertificateOptions &options)
    {
        card = certificate(cardKey, authorityKey, authority.get(), options);
    }

    ByteVector content(const std::string &expiration = date(30)) const
    {
        return tlv(0x30, FASCN) + tlv(0x34, ByteVector(16)) +
               tlv(0x35, ByteVector(expiration.begin(), expiration.end()));
    }
    ByteVector chuid(const ByteVector &signedContent) const
    {
        const ByteVector end = {0xFE, 0x00};
        return tlv(0x53, signedContent +
                             tlv(0x3E, sign(signedContent + end, signer, signerKey)) + end);
    }
    ByteVector chuid() const { return chuid(content()); }
    ByteVector cardCertificate() const
    {
        return tlv(0x53, tlv(0x70, der(card.get(), i2d_X509)) + ByteVector({0x71, 0x01, 0x00, 0xFE, 0x00}));
    }
    std::vector<ByteVector> trusted() const { return {der(authority.get(), i2d_X509)}; }

    EvpKeyPtr authorityKey, signerKey, cardKey;
    CertPtr authority, signer, card;
};

/// A card with a card authentication key, which only accepts what the specifications have.
struct Card
{
    Card(const ByteVector &chuid, const ByteVector &certificate, EvpKeyPtr cardKey, uint16_t model = 0x0103)
        : model(model)
        , cardKey(cardKey)
        , transport(std::make_shared<FakeDataTransport>(
              [this](const ByteVector &apdu) { return answer(apdu); }))
        , chip(std::make_shared<TwicChip>())
    {
        objects[TWIC_AID][{0x5F, 0xC1, 0x02}] = chuid;
        objects[(model & 0x7FFF) == 0x0101 ? PIV_AID : TWIC_AID][{0x5F, 0xC1, 0x01}] = certificate;

        auto commands = std::make_shared<TwicISO7816Commands>();
        auto adapter  = std::make_shared<ISO7816ReaderCardAdapter>();
        adapter->setDataTransport(transport);
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);
    }

    explicit Card(const Issuer &issuer, uint16_t model = 0x0103)
        : Card(issuer.chuid(), issuer.cardCertificate(), issuer.cardKey, model)
    {
    }

    TwicVerificationResult verify(const std::vector<ByteVector> &trusted,
                                  std::chrono::system_clock::time_point now = NOW)
    {
        return TwicAccessControlCardService(chip).verifyCard(trusted, now);
    }

    ByteVector answer(const ByteVector &apdu)
    {
        const ByteVector header(apdu.begin(), apdu.begin() + 4);
        if (header == ByteVector({0x00, 0xC0, 0x00, 0x00}))
            return next();
        check(apdu.size() >= 5u + apdu[4]);
        const ByteVector data(apdu.begin() + 5, apdu.begin() + 5 + apdu[4]);
        const bool hasLe = apdu.size() == 6u + apdu[4];

        if (header == ByteVector({0x00, 0xA4, 0x04, 0x00}) && hasLe)
        {
            if (!objects.count(data))
                return {0x6A, 0x82};
            application = data;
            remaining   = model == 0 ? ByteVector()
                                     : tlv(0x61, tlv(0x4F, data + ByteVector({uint8_t(model >> 8), uint8_t(model)})));
            return next();
        }
        if (header == ByteVector({0x00, 0xCB, 0x3F, 0xFF}) && hasLe)
        {
            const auto &available = objects[application];
            const auto object     = available.find(ByteVector(data.begin() + 2, data.end()));
            if (object == available.end())
                return {0x6A, 0x82};
            remaining = object->second;
            return next();
        }
        // Only the application with the certificate has the key.
        if (apdu[1] == 0x87 && apdu[3] == 0x9E && objects[application].count({0x5F, 0xC1, 0x01}))
        {
            chained = chained + data;
            if (apdu[0] == 0x10)
                return hasLe ? ByteVector({0x67, 0x00}) : ByteVector({0x90, 0x00});
            return hasLe ? authenticate(apdu[2]) : ByteVector({0x67, 0x00});
        }
        return {0x6D, 0x00};
    }

    ByteVector authenticate(uint8_t algorithm)
    {
        const int bits         = EVP_PKEY_get_bits(cardKey.get());
        const uint8_t expected = bits == 2048 ? 0x07 : bits == 3072 ? 0x05 : bits == 256 ? 0x11 : 0x14;
        const auto fields      = TLV::parse_tlvs_der(TLV::parse_tlvs_der(chained, true).at(0)->value(), true);
        chained.clear();
        if (algorithm != expected || fields.size() != 2 || fields[0]->tag() != 0x82 ||
            !fields[0]->value().empty() || fields[1]->tag() != 0x81)
            return {0x6A, 0x80};
        const ByteVector challenge = fields[1]->value();

        // The card does not know about paddings, only the raw operation.
        std::shared_ptr<EVP_PKEY_CTX> ctx(EVP_PKEY_CTX_new(cardKey.get(), nullptr), EVP_PKEY_CTX_free);
        const bool rsa = EVP_PKEY_get_base_id(cardKey.get()) == EVP_PKEY_RSA;
        check(EVP_PKEY_sign_init(ctx.get()) == 1 &&
              (!rsa || EVP_PKEY_CTX_set_rsa_padding(ctx.get(), RSA_NO_PADDING) == 1));
        if (challenge.size() != static_cast<size_t>(bits / 8))
            return {0x6A, 0x80};
        size_t size = 0;
        check(EVP_PKEY_sign(ctx.get(), nullptr, &size, challenge.data(), challenge.size()) == 1);
        ByteVector signature(size);
        check(EVP_PKEY_sign(ctx.get(), signature.data(), &size, challenge.data(), challenge.size()) == 1);
        signature.resize(size);
        if (replay.empty())
            replay = signature;
        remaining = tlv(0x7C, tlv(0x82, replaying ? replay : signature));
        return next();
    }

    ByteVector next()
    {
        const size_t length = std::min<size_t>(256, remaining.size());
        ByteVector r(remaining.begin(), remaining.begin() + length);
        remaining.erase(remaining.begin(), remaining.begin() + length);
        const size_t left = remaining.size();
        return r + (left ? ByteVector({0x61, uint8_t(left > 0xFF ? 0 : left)}) : ByteVector({0x90, 0x00}));
    }

    uint16_t model;
    EvpKeyPtr cardKey;
    bool replaying = false;
    ByteVector replay;
    std::map<ByteVector, std::map<ByteVector, ByteVector>> objects;
    ByteVector application, remaining, chained;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<TwicChip> chip;
};

void expectFailure(const TwicVerificationResult &result, bool dataGenuine, bool cardGenuine,
                   const std::string &error)
{
    EXPECT_FALSE(result.isGenuine());
    EXPECT_EQ(dataGenuine, result.dataGenuine);
    EXPECT_EQ(cardGenuine, result.cardGenuine);
    ASSERT_FALSE(result.errors.empty());
    EXPECT_NE(std::string::npos, result.errors[0].find(error)) << result.errors[0];
}
}

TEST(PIVVerifier, genuineCards)
{
    for (const std::string type : {"RSA2048", "RSA3072", "P-256", "P-384"})
        for (uint16_t model : {0x0101, 0x8101, 0x0103, 0x0104, 0x0000})
        {
            const Issuer issuer(type);
            Card card(issuer, model);
            const auto result = card.verify(issuer.trusted());
            EXPECT_TRUE(result.isGenuine()) << type << " " << model;
            for (const auto &error : result.errors)
                ADD_FAILURE() << type << " " << model << " " << error;
            ASSERT_TRUE(result.fascn);
            EXPECT_EQ(92446u, result.fascn->getUid());
        }
}

TEST(PIVVerifier, unknownModelWithOnlyPIVKey)
{
    const Issuer issuer;
    Card card(issuer, 0x0101);
    card.model = 0; // The card does not tell its version.
    EXPECT_TRUE(card.verify(issuer.trusted()).isGenuine());
}

TEST(PIVVerifier, readingNeedsNoVerification)
{
    // Nobody signed this card, and it has no key at all.
    Card card(tlv(0x53, Issuer().content() + ByteVector({0xFE, 0x00})), {}, nullptr);
    const auto format = std::dynamic_pointer_cast<FASCN200BitFormat>(
        TwicAccessControlCardService(card.chip).readFormat(nullptr, nullptr, nullptr));
    ASSERT_TRUE(format);
    EXPECT_EQ(92446u, format->getUid());
    EXPECT_FALSE(card.verify(Issuer().trusted()).isGenuine());
}

TEST(PIVVerifier, trustedCertificates)
{
    const Issuer issuer;
    // Same name, another key: as when the authority changes from RSA to ECC.
    CertificateOptions options;
    options.authority   = true;
    const auto otherKey = key("RSA2048", 5);
    const auto sameName = der(certificate(otherKey, otherKey, nullptr, options).get(), i2d_X509);

    Card card(issuer);
    expectFailure(card.verify({}), false, false, "not issued by a trusted authority");
    expectFailure(card.verify({sameName}), false, false, "not trusted");
    EXPECT_TRUE(card.verify({sameName, issuer.trusted()[0]}).isGenuine());

    std::shared_ptr<BIO> bio(BIO_new(BIO_s_mem()), BIO_free);
    PEM_write_bio_X509(bio.get(), issuer.authority.get());
    char *text      = nullptr;
    const long size = BIO_get_mem_data(bio.get(), &text);
    EXPECT_TRUE(card.verify({ByteVector(text, text + size)}).isGenuine());

    EXPECT_THROW(card.verify({ByteVector({1, 2, 3})}), LibLogicalAccessException);
    EXPECT_THROW(card.verify({ByteVector()}), LibLogicalAccessException);
}

TEST(PIVVerifier, alteredCHUID)
{
    const Issuer issuer;
    const ByteVector chuid = issuer.chuid();
    // FASC-N, GUID, date
    const std::vector<size_t> positions = {4 + 2 + 10, 4 + 27 + 5, 4 + 27 + 18 + 9};
    for (size_t position : positions)
    {
        ByteVector altered = chuid;
        altered[position] ^= 0x01;
        const PIVDataObject object(PIV_OBJECT_CHUID, altered);
        EXPECT_THROW(PIVVerifier(issuer.trusted()).verifyCHUID(object), LibLogicalAccessException);
    }
    const PIVDataObject original(PIV_OBJECT_CHUID, chuid);
    EXPECT_NO_THROW(PIVVerifier(issuer.trusted()).verifyCHUID(original));

    // Without the last element, which is signed too
    ByteVector content = original.getContentWithout(0xFE);
    content            = content + tlv(0x3E, original.get(0x3E));
    EXPECT_THROW(PIVVerifier(issuer.trusted()).verifyCHUID(PIVDataObject(PIV_OBJECT_CHUID, content)),
                 LibLogicalAccessException);
}

TEST(PIVVerifier, lengthsAreSignedAsEncoded)
{
    const Issuer issuer;
    const std::string expiration = date(30);
    const ByteVector content     = ByteVector({0x30, 0x82, 0x00, 0x19}) + FASCN +
                               ByteVector({0x34, 0x81, 0x10}) + ByteVector(16) +
                               tlv(0x35, ByteVector(expiration.begin(), expiration.end()));
    Card card(issuer.chuid(content), issuer.cardCertificate(), issuer.cardKey);
    EXPECT_TRUE(card.verify(issuer.trusted()).isGenuine());
}

TEST(PIVVerifier, signatureOfSomethingElse)
{
    const Issuer issuer;
    const ByteVector content = issuer.content();
    const ByteVector end     = {0xFE, 0x00};
    const auto verify        = [&](const ByteVector &signature) {
        const PIVDataObject object(PIV_OBJECT_CHUID, content + tlv(0x3E, signature) + end);
        PIVVerifier(issuer.trusted()).verifyCHUID(object);
    };
    EXPECT_NO_THROW(verify(sign(content + end, issuer.signer, issuer.signerKey)));
    // A signature of a biometric object, one with its own content, then not a signature.
    EXPECT_THROW(verify(sign(content + end, issuer.signer, issuer.signerKey, "2.16.840.1.101.3.6.2")),
                 LibLogicalAccessException);
    EXPECT_THROW(verify(sign(content + end, issuer.signer, issuer.signerKey, "2.16.840.1.101.3.6.1", false)),
                 LibLogicalAccessException);
    EXPECT_THROW(verify({0x30, 0x00}), LibLogicalAccessException);
    EXPECT_THROW(verify({}), LibLogicalAccessException);
}

TEST(PIVVerifier, cardCannotIssueCards)
{
    // The holder of a genuine card has it sign another CHUID.
    Issuer issuer;
    issuer.signerKey = issuer.cardKey;
    issuer.signer    = issuer.card;
    expectFailure(Card(issuer).verify(issuer.trusted()), false, true, "not allowed to issue");
}

TEST(PIVVerifier, copiedCard)
{
    const Issuer issuer;
    // Without the key
    Card noKey(issuer.chuid(), issuer.cardCertificate(), key("P-384", 7));
    expectFailure(noKey.verify(issuer.trusted()), true, false, "does not have the key");

    // Without the certificate
    Card noCertificate(issuer.chuid(), {}, issuer.cardKey);
    expectFailure(noCertificate.verify(issuer.trusted()), true, false, "");

    // With the certificate and the key of another genuine card
    Issuer other;
    CertificateOptions options;
    options.fascn = FASCN;
    options.fascn[5] ^= 0x01;
    other.setCard(options);
    expectFailure(Card(other).verify(other.trusted()), true, false, "belongs to another card");
    options.fascn.clear();
    other.setCard(options);
    expectFailure(Card(other).verify(other.trusted()), true, false, "belongs to another card");

    // Repeating a previous answer
    Card replaying(issuer);
    EXPECT_TRUE(replaying.verify(issuer.trusted()).isGenuine());
    replaying.replaying = true;
    expectFailure(replaying.verify(issuer.trusted()), true, false, "does not have the key");
}

TEST(PIVVerifier, validityPeriods)
{
    Issuer issuer;
    Card card(issuer);
    using days = std::chrono::hours;
    EXPECT_TRUE(card.verify(issuer.trusted(), NOW + days(24 * 30)).isGenuine());
    const auto expired = card.verify(issuer.trusted(), NOW + days(24 * 31));
    expectFailure(expired, true, true, "has expired");
    EXPECT_TRUE(expired.expired);
    // Neither the certificates are valid.
    expectFailure(card.verify(issuer.trusted(), NOW + days(24 * 101)), false, false, "not trusted");
    expectFailure(card.verify(issuer.trusted(), NOW - days(24 * 11)), false, false, "not trusted");

    CertificateOptions options;
    options.fascn   = FASCN;
    options.lastDay = -1;
    issuer.setCard(options);
    expectFailure(Card(issuer).verify(issuer.trusted()), true, false, "not trusted");
}

TEST(PIVVerifier, unsupportedCertificates)
{
    const Issuer issuer;
    ByteVector compressed = issuer.cardCertificate();
    compressed[compressed.size() - 3] = 0x01;
    Card card(issuer.chuid(), compressed, issuer.cardKey);
    expectFailure(card.verify(issuer.trusted()), true, false, "Compressed");

    Issuer curve;
    curve.cardKey = key("P-521", 0);
    CertificateOptions options;
    options.fascn = FASCN;
    curve.setCard(options);
    expectFailure(Card(curve).verify(curve.trusted()), true, false, "Unsupported");
}

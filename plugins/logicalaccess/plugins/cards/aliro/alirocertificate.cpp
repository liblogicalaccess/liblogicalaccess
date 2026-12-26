/**
 * \file alirocertificate.cpp
 * \brief Certificates of Aliro.
 */

#include <logicalaccess/plugins/cards/aliro/alirocertificate.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocrypto.hpp>
#include <logicalaccess/plugins/cards/aliro/alirotlv.hpp>
#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/crypto/x509V3Certificate.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/obj_mac.h>

#include <initializer_list>

namespace logicalaccess
{
namespace aliro
{
namespace
{
constexpr unsigned char INTEGER          = 0x02;
constexpr unsigned char BIT_STRING       = 0x03;
constexpr unsigned char OCTET_STRING     = 0x04;
constexpr unsigned char OBJECT_ID        = 0x06;
constexpr unsigned char UTF8_STRING      = 0x0C;
constexpr unsigned char UTC_TIME         = 0x17;
constexpr unsigned char GENERALIZED_TIME = 0x18;
constexpr unsigned char SEQUENCE         = 0x30;
constexpr unsigned char SET              = 0x31;
constexpr size_t UTC_TIME_SIZE           = 13;

constexpr size_t FIELDS_COUNT   = 7;
constexpr unsigned char FIELD_0 = 0x80;
constexpr size_t PUBLIC_KEY     = 5;
constexpr size_t SIGNATURE      = 6;

ByteVector ascii(const std::string &text)
{
    return ByteVector(text.begin(), text.end());
}

/// Serial number, issuer, dates and subject that are not sent.
const std::vector<ByteVector> &getDefaults()
{
    static const std::vector<ByteVector> defaults = {
        {0x01}, ascii("issuer"), ascii("200101000000Z"), ascii("490101000000Z"),
        ascii("subject")};
    return defaults;
}

ByteVector join(std::initializer_list<ByteVector> parts)
{
    ByteVector result;
    for (const auto &part : parts)
        result.insert(result.end(), part.begin(), part.end());
    return result;
}

/// Go down in constructed data, and check the tag of the last one.
TLVData getItem(const ByteVector &data, std::initializer_list<size_t> path, unsigned char tag)
{
    TLVData item;
    item.value = data;
    for (const auto index : path)
    {
        const auto children = parseTLV(item.value);
        EXCEPTION_ASSERT_WITH_LOG(index < children.size(), LibLogicalAccessException,
                                  "A field is missing in the certificate.");
        item = children[index];
    }
    EXCEPTION_ASSERT_WITH_LOG(item.tag == tag || (tag == UTC_TIME &&
                                                  item.tag == GENERALIZED_TIME),
                              LibLogicalAccessException,
                              "Unexpected field in the certificate.");
    return item;
}

ByteVector encodeName(const ByteVector &name)
{
    const ByteVector commonName = {0x55, 0x04, 0x03};
    return encodeTLV(
        SEQUENCE, encodeTLV(SET, encodeTLV(SEQUENCE, join({encodeTLV(OBJECT_ID, commonName),
                                                           encodeTLV(UTF8_STRING, name)}))));
}

ByteVector encodeTime(const ByteVector &time)
{
    return encodeTLV(time.size() == UTC_TIME_SIZE ? UTC_TIME : GENERALIZED_TIME, time);
}

ByteVector encodeExtensions(const ByteVector &issuerPublicKey)
{
    const ByteVector isTrue = {0x01, 0x01, 0xFF};
    const auto keyId =
        encodeTLV(SEQUENCE, encodeTLV(0x80, openssl::SHA1Hash(issuerPublicKey)));
    const auto authorityKey = encodeTLV(
        SEQUENCE,
        join({encodeTLV(OBJECT_ID, {0x55, 0x1D, 0x23}), encodeTLV(OCTET_STRING, keyId)}));
    const auto constraints = encodeTLV(
        SEQUENCE, join({encodeTLV(OBJECT_ID, {0x55, 0x1D, 0x13}), isTrue,
                        encodeTLV(OCTET_STRING, encodeTLV(SEQUENCE, {}))}));
    // Digital signature only
    const auto usage = encodeTLV(
        SEQUENCE, join({encodeTLV(OBJECT_ID, {0x55, 0x1D, 0x0F}), isTrue,
                        encodeTLV(OCTET_STRING, encodeTLV(BIT_STRING, {0x07, 0x80}))}));
    return encodeTLV(0xA3, encodeTLV(SEQUENCE, join({authorityKey, constraints, usage})));
}

ByteVector buildCertificate(const std::vector<ByteVector> &fields,
                            const ByteVector &issuerPublicKey)
{
    const auto ecdsaWithSHA256 = encodeTLV(
        SEQUENCE, encodeTLV(OBJECT_ID, {0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02}));
    const auto keyOnP256 = encodeTLV(
        SEQUENCE,
        join({encodeTLV(OBJECT_ID, {0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01}),
              encodeTLV(OBJECT_ID, {0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07})}));
    const auto version3 = encodeTLV(0xA0, encodeTLV(INTEGER, {0x02}));

    const auto body = encodeTLV(
        SEQUENCE,
        join({version3, encodeTLV(INTEGER, fields[0]), ecdsaWithSHA256, encodeName(fields[1]),
              encodeTLV(SEQUENCE, join({encodeTime(fields[2]), encodeTime(fields[3])})),
              encodeName(fields[4]),
              encodeTLV(SEQUENCE,
                        join({keyOnP256, encodeTLV(BIT_STRING, fields[PUBLIC_KEY])})),
              encodeExtensions(issuerPublicKey)}));
    return encodeTLV(SEQUENCE,
                     join({body, ecdsaWithSHA256, encodeTLV(BIT_STRING, fields[SIGNATURE])}));
}
}

ByteVector compressCertificate(const ByteVector &certificate,
                               const ByteVector &issuerPublicKey)
{
    const std::vector<ByteVector> fields = {
        getItem(certificate, {0, 0, 1}, INTEGER).value,
        getItem(certificate, {0, 0, 3, 0, 0, 1}, UTF8_STRING).value,
        getItem(certificate, {0, 0, 4, 0}, UTC_TIME).value,
        getItem(certificate, {0, 0, 4, 1}, UTC_TIME).value,
        getItem(certificate, {0, 0, 5, 0, 0, 1}, UTF8_STRING).value,
        getItem(certificate, {0, 0, 6, 1}, BIT_STRING).value,
        getItem(certificate, {0, 2}, BIT_STRING).value};
    EXCEPTION_ASSERT_WITH_LOG(buildCertificate(fields, issuerPublicKey) == certificate,
                              LibLogicalAccessException,
                              "The certificate isn't one of an Aliro reader, or has another "
                              "issuer.");
    EXCEPTION_ASSERT_WITH_LOG(verifyCertificate(certificate, issuerPublicKey),
                              LibLogicalAccessException,
                              "The signature of the certificate is wrong.");

    ByteVector data;
    for (size_t i = 0; i < fields.size(); ++i)
    {
        if (i < getDefaults().size() && fields[i] == getDefaults()[i])
            continue;
        data = join({data, encodeTLV(static_cast<unsigned char>(FIELD_0 + i), fields[i])});
    }
    const ByteVector profile = {0x00, 0x00};
    return encodeTLV(SEQUENCE,
                     join({encodeTLV(OCTET_STRING, profile), encodeTLV(SEQUENCE, data)}));
}

ByteVector decompressCertificate(const ByteVector &compressed,
                                 const ByteVector &issuerPublicKey)
{
    EXCEPTION_ASSERT_WITH_LOG(getItem(compressed, {0, 0}, OCTET_STRING).value ==
                                  ByteVector({0x00, 0x00}),
                              LibLogicalAccessException,
                              "Unknown compression of an Aliro certificate.");
    auto fields = getDefaults();
    fields.resize(FIELDS_COUNT);
    size_t next = 0;
    for (const auto &item : parseTLV(getItem(compressed, {0, 1}, SEQUENCE).value))
    {
        const size_t index = static_cast<size_t>(item.tag) - FIELD_0;
        EXCEPTION_ASSERT_WITH_LOG(item.tag >= FIELD_0 && index >= next && index < FIELDS_COUNT,
                                  LibLogicalAccessException,
                                  "Unexpected field in the compressed certificate.");
        fields[index] = item.value;
        next          = index + 1;
    }
    EXCEPTION_ASSERT_WITH_LOG(!fields[PUBLIC_KEY].empty() && !fields[SIGNATURE].empty(),
                              LibLogicalAccessException,
                              "The compressed certificate has no key or no signature.");
    return buildCertificate(fields, issuerPublicKey);
}

bool verifyCertificate(const ByteVector &certificate, const ByteVector &issuerPublicKey)
{
    const X509V3Certificate x509(certificate);
    if (x509.getSignatureAlgorithmNID() != NID_ecdsa_with_SHA256)
        return false;
    const auto signature = decodeECDSASignatureDER(x509.getSignatureValue());
    auto raw             = signature.r;
    raw.insert(raw.end(), signature.s.begin(), signature.s.end());
    return verify(issuerPublicKey, x509.getTBSCertificateDER(), raw);
}

ByteVector getCertificatePublicKey(const ByteVector &certificate)
{
    const X509V3Certificate x509(certificate);
    EXCEPTION_ASSERT_WITH_LOG(x509.getPublicKeyCurveNID() == NID_X9_62_prime256v1,
                              LibLogicalAccessException,
                              "The key of an Aliro certificate must be on P-256.");
    auto key = getItem(x509.getSubjectPublicKeyInfoDER(), {0, 1}, BIT_STRING).value;
    EXCEPTION_ASSERT_WITH_LOG(!key.empty(), LibLogicalAccessException,
                              "The certificate has no public key.");
    key.erase(key.begin());
    getX(key);
    return key;
}
}
}

/**
 * \file basic_certificate.cpp
 * \brief Offline tests of the X.509 certificate, public key and DUOX certificate validation classes.
 *
 * Tests :
 *  - X509V3Certificate : DER parsing (empty, malformed, trailing data, oversized input), copy / move semantics,
 *    transactional replacement, signature verification and DER component encoding
 *  - PublicKey : ownership and instance independence, P-256 / Brainpool curves, uncompressed EC points
 *  - DUOXCertificateValidator : DUOX certificate parsing and structure checks, issuer signature,
 *    certificate chains (one or two levels, wrong root or curve, empty, too long, malformed intermediate)
 *  - Effective access rights computation
 *
 * Certificates and keys are generated in memory with OpenSSL : no reader, card or SAM is required.
 */

#include <logicalaccess/plugins/cards/duox/duoxCertificateValidator.hpp>
#include <logicalaccess/plugins/crypto/public_key.hpp>
#include <logicalaccess/plugins/crypto/x509V3Certificate.hpp>

#include <common/test_format.hpp>
#include <common/test_openssl.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>
#include <common/test_assert.hpp>

#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

using namespace logicalaccess;
using namespace basic_test;

namespace
{

// ==============================================
// Helpers
// ==============================================

void requireOpenSSL(bool condition, const std::string &message)
{
    if (!condition)
        opensslFailure(message);
}

// ==============================================
// OpenSSL RAII
// ==============================================

// EVPKeyPtr / EVPKeyContextPtr / generateECKey / getUncompressedPublicPoint : common/test_openssl.hpp

struct X509Deleter
{
    void operator()(X509 *certificate) const noexcept
    {
        if (certificate != nullptr)
            X509_free(certificate);
    }
};

struct X509ExtensionDeleter
{
    void operator()(X509_EXTENSION *extension) const noexcept
    {
        if (extension != nullptr)
            X509_EXTENSION_free(extension);
    }
};

struct X509NameDeleter
{
    void operator()(X509_NAME *name) const noexcept
    {
        if (name != nullptr)
            X509_NAME_free(name);
    }
};

using X509Ptr = std::unique_ptr<X509, X509Deleter>;
using X509ExtensionPtr = std::unique_ptr<X509_EXTENSION, X509ExtensionDeleter>;
using X509NamePtr = std::unique_ptr<X509_NAME, X509NameDeleter>;

// ==============================================
// Certificate diagnostics
// ==============================================

void printCertificate(const ByteVector &der)
{
    if (der.empty())
        throw std::invalid_argument("printCertificate : certificate is empty");

    const unsigned char *cursor = der.data();
    X509Ptr certificate(d2i_X509(nullptr, &cursor, static_cast<long>(der.size())));

    if (!certificate)
        throw std::runtime_error("printCertificate : unable to parse DER certificate : " + opensslErrorString());
    if (cursor != der.data() + der.size())
        throw std::runtime_error("printCertificate : trailing data after certificate");

    log::plain("\n---------- X.509 CERTIFICATE ----------");

    if (X509_print_fp(stdout, certificate.get()) != 1)
        throw std::runtime_error("printCertificate : X509_print_fp failed : " + opensslErrorString());

    log::plain("---------------------------------------");
}

void saveDERCertificate(const ByteVector &der, const std::string &path)
{
    if (der.empty())
        throw std::invalid_argument("saveDERCertificate : certificate is empty");

    std::ofstream file(path, std::ios::binary | std::ios::trunc);

    if (!file)
        throw std::runtime_error("saveDERCertificate : unable to open : " + path);

    file.write(reinterpret_cast<const char *>(der.data()), static_cast<std::streamsize>(der.size()));

    if (!file)
        throw std::runtime_error("saveDERCertificate : failed writing : " + path);
}

// ==============================================
// OpenSSL helpers
// ==============================================

int getEVPPublicKeyCurveNID(EVP_PKEY *key)
{
    if (key == nullptr)
        throw std::invalid_argument("getEVPPublicKeyCurveNID : null key");

    std::array<char, 128> groupNameBuffer{};
    std::size_t groupNameLength = 0;

    if (EVP_PKEY_get_utf8_string_param(key, OSSL_PKEY_PARAM_GROUP_NAME, groupNameBuffer.data(),
                                       groupNameBuffer.size(), &groupNameLength) != 1)
    {
        opensslFailure("EVP_PKEY_get_utf8_string_param(group-name)");
    }

    const std::string groupName(groupNameBuffer.data(), groupNameLength);

    const int nid = OBJ_txt2nid(groupName.c_str());
    if (nid == NID_undef)
        throw std::runtime_error("Unknown EC group name : " + groupName);

    return nid;
}

// ==============================================
// Certificate generation
// ==============================================

struct GeneratedCertificate
{
    ByteVector der;
    std::shared_ptr<PublicKey> publicKey;
};

X509_NAME *createName(X509 *certificate, const char *commonName)
{
    X509_NAME *name = X509_get_subject_name(certificate);

    if (name == nullptr)
        opensslFailure("X509_get_subject_name");

    if (X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>(commonName),
                                   -1, -1, 0) != 1)
    {
        opensslFailure("X509_NAME_add_entry_by_txt");
    }

    return name;
}

ByteVector serializeCertificate(X509 *certificate)
{
    const int length = i2d_X509(certificate, nullptr);
    if (length <= 0)
        opensslFailure("i2d_X509(size)");

    ByteVector result(static_cast<std::size_t>(length));
    unsigned char *cursor = result.data();

    const int encodedLength = i2d_X509(certificate, &cursor);
    if (encodedLength != length)
        throw std::runtime_error("i2d_X509 returned inconsistent length");

    return result;
}

GeneratedCertificate createCertificate(int curveNID, EVP_PKEY *subjectKey,
                                       EVP_PKEY *issuerKey, const char *subjectName,
                                       const char *issuerName, long serialNumber,
                                       bool caCertificate)
{
    (void)curveNID;

    if (subjectKey == nullptr)
        throw std::invalid_argument("createCertificate : subject key is null");
    if (issuerKey == nullptr)
        throw std::invalid_argument("createCertificate : issuer key is null");

    X509Ptr certificate(X509_new());

    if (!certificate)
        opensslFailure("X509_new");
    // X.509 v3 => internal version value 2
    if (X509_set_version(certificate.get(), 2) != 1)
        opensslFailure("X509_set_version");

    ASN1_INTEGER *serial = X509_get_serialNumber(certificate.get());

    if (serial == nullptr)
        opensslFailure("X509_get_serialNumber");
    if (ASN1_INTEGER_set(serial, serialNumber) != 1)
        opensslFailure("ASN1_INTEGER_set");
    if (X509_gmtime_adj(X509_getm_notBefore(certificate.get()), 0) == nullptr)
        opensslFailure("X509_gmtime_adj(notBefore)");
    if (X509_gmtime_adj(X509_getm_notAfter(certificate.get()), 60L * 60L * 24L * 365L) == nullptr)
        opensslFailure("X509_gmtime_adj(notAfter)");

    X509_NAME *subject = createName(certificate.get(), subjectName);

    if (X509_set_subject_name(certificate.get(), subject) != 1)
        opensslFailure("X509_set_subject_name");

    X509NamePtr issuer(X509_NAME_new());

    if (!issuer)
        opensslFailure("X509_NAME_new");
    if (X509_NAME_add_entry_by_txt(issuer.get(), "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>(issuerName),
                                   -1, -1, 0) != 1)
    {
        opensslFailure("X509_NAME_add_entry_by_txt(issuer)");
    }
    if (X509_set_issuer_name(certificate.get(), issuer.get()) != 1)
        opensslFailure("X509_set_issuer_name");
    if (X509_set_pubkey(certificate.get(), subjectKey) != 1)
        opensslFailure("X509_set_pubkey");

    // X.509v3 extensions
    X509V3_CTX extensionContext;
    X509V3_set_ctx_nodb(&extensionContext);
    X509V3_set_ctx(&extensionContext, certificate.get(), certificate.get(), nullptr, nullptr, 0);

    const char *const basicConstraintsConfiguration = caCertificate ? "CA:TRUE" : "CA:FALSE";

    X509ExtensionPtr basicConstraints(X509V3_EXT_conf_nid(nullptr, &extensionContext, NID_basic_constraints,
                            basicConstraintsConfiguration));

    if (!basicConstraints)
        opensslFailure("X509V3_EXT_conf_nid(basicConstraints)");
    if (X509_add_ext(certificate.get(), basicConstraints.get(), -1) != 1)
        opensslFailure("X509_add_ext(basicConstraints)");

    const char *const keyUsageConfiguration =
        caCertificate ? "keyCertSign,cRLSign" : "digitalSignature,keyAgreement";

    X509ExtensionPtr keyUsage(X509V3_EXT_conf_nid(nullptr, &extensionContext, NID_key_usage, keyUsageConfiguration));

    if (!keyUsage)
        opensslFailure("X509V3_EXT_conf_nid(keyUsage)");
    if (X509_add_ext(certificate.get(), keyUsage.get(), -1) != 1)
        opensslFailure("X509_add_ext(keyUsage)");
    // Sign using ECDSA/SHA-256
    if (X509_sign(certificate.get(), issuerKey, EVP_sha256()) <= 0)
        opensslFailure("X509_sign");

    GeneratedCertificate result;
    result.der = serializeCertificate(certificate.get());

    // Returns a fresh EVP_PKEY reference; ownership is transferred to PublicKey
    EVP_PKEY *publicKeyReference = X509_get_pubkey(certificate.get());

    if (publicKeyReference == nullptr)
        opensslFailure("X509_get_pubkey");

    result.publicKey = std::make_shared<PublicKey>(publicKeyReference);

    return result;
}

struct CertificateFixture
{
    EVPKeyPtr key;
    GeneratedCertificate certificate;
};

CertificateFixture createSelfSignedCertificate(int curveNID)
{
    CertificateFixture result;
    result.key = generateECKey(curveNID);
    result.certificate = createCertificate(curveNID, result.key.get(), result.key.get(),
                          "LLA Self Signed Test", "LLA Self Signed Test", 1, false);

    return result;
}

struct ChainFixture
{
    EVPKeyPtr rootKey;
    EVPKeyPtr leafKey;

    GeneratedCertificate root;
    GeneratedCertificate leaf;
};

ChainFixture createRootAndLeafChain(int curveNID)
{
    ChainFixture result;
    result.rootKey = generateECKey(curveNID);
    result.leafKey = generateECKey(curveNID);
    result.root = createCertificate(curveNID, result.rootKey.get(), result.rootKey.get(),
                                    "LLA DUOX Test Root", "LLA DUOX Test Root", 1, true);
    result.leaf = createCertificate(curveNID, result.leafKey.get(), result.rootKey.get(),
                          "LLA DUOX Test Reader", "LLA DUOX Test Root", 2, false);
    return result;
}

// ==============================================
// X509V3Certificate tests
// ==============================================

void testEmptyCertificate()
{
    log::section("X509V3Certificate : empty input");
    expectThrows<std::invalid_argument>(
        [] { X509V3Certificate certificate(ByteVector{}); },
        "constructing certificate from empty ByteVector");

    X509V3Certificate certificate;

    require(!certificate.isValid(), "default certificate must be invalid");

    log::pass("Empty input correctly rejected.");
    log::pass("Default object correctly remains invalid.");
}

void testEmptyStringCertificate()
{
    log::section("X509V3Certificate : empty string");

    const std::string empty;

    expectThrows<std::invalid_argument>(
        [&empty] { X509V3Certificate certificate(empty); },
        "constructing certificate from empty std::string");

    log::pass("Empty binary string correctly rejected.");
}

void testInvalidCertificate()
{
    log::section("X509V3Certificate : malformed DER");

    const ByteVector invalid = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    expectThrows([&invalid] { X509V3Certificate certificate(invalid); }, "constructing certificate from malformed DER");

    log::pass("Malformed DER correctly rejected.");
}

void testTrailingData()
{
    log::section("X509V3Certificate : DER trailing data rejection");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    ByteVector malformed = fixture.certificate.der;
    malformed.push_back(0x00);

    expectThrows<std::invalid_argument>([&malformed] { X509V3Certificate certificate(malformed); },
                                        "valid certificate followed by trailing byte");

    log::pass("Trailing data correctly rejected.");
}

void testValidCertificate()
{
    log::section("X509V3Certificate : complete valid certificate");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(fixture.certificate.der);
    require(certificate.isValid(), "certificate must be valid");
    require(certificate.getDERData() == fixture.certificate.der, "getDERData() must preserve exact DER input");
    require(certificate.getX509() != nullptr, "getX509() must return underlying X509");
    require(certificate.getVersion() == 2, "certificate must be X.509 v3");
    require(certificate.getPublicKeyType() == EVP_PKEY_EC, "certificate public key must be EC");
    require(certificate.getPublicKeyCurveNID() == NID_X9_62_prime256v1, "certificate must use NIST P-256");
    require(certificate.getSignatureAlgorithmNID() == NID_ecdsa_with_SHA256, "certificate must use ECDSA with SHA-256");

    const auto publicKey = certificate.getKey();
    require(publicKey != nullptr, "getKey() must return a public key");
    require(publicKey->getPublicKey() != nullptr, "returned PublicKey must contain an EVP_PKEY");

    const ByteVector serial = certificate.getSerialNumber();
    require(!serial.empty(), "serial number must not be empty");
    require(serial.size() <= 4, "test certificate serial must fit DUOX four-byte limit");

    const ByteVector signature = certificate.getSignatureValue();
    require(!signature.empty(), "certificate signature must not be empty");

    const ByteVector tbs = certificate.getTBSCertificateDER();
    require(!tbs.empty(), "TBSCertificate DER must not be empty");

    const ByteVector spki = certificate.getSubjectPublicKeyInfoDER();
    require(!spki.empty(), "SubjectPublicKeyInfo DER must not be empty");

    log::field("DER size", certificate.getDERData().size());
    log::field("X.509 version", static_cast<int>(certificate.getVersion()));
    log::field("Public key type NID", certificate.getPublicKeyType());
    log::field("Curve NID", certificate.getPublicKeyCurveNID());
    log::field("Signature algorithm NID", certificate.getSignatureAlgorithmNID());
    log::field("Serial size", serial.size());
    log::field("TBS size", tbs.size());
    log::field("SPKI size", spki.size());
    log::field("Signature size", signature.size());
    log::field("Serial", toHex(serial));

    log::pass("Certificate representation validated successfully.");
}

void testMultipleCertificateInstances()
{
    log::section("X509V3Certificate : independent certificate instances");

    const CertificateFixture firstFixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    const CertificateFixture secondFixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate first(firstFixture.certificate.der);
    X509V3Certificate second(secondFixture.certificate.der);

    require(first.isValid(), "first certificate must be valid");
    require(second.isValid(), "second certificate must be valid");
    require(first.getDERData() == firstFixture.certificate.der, "first certificate must retain its own DER");
    require(second.getDERData() == secondFixture.certificate.der, "second certificate must retain its own DER");
    require(first.getX509() != nullptr, "first certificate must own an X509 object");
    require(second.getX509() != nullptr, "second certificate must own an X509 object");
    require(first.getX509() != second.getX509(), "certificate instances must own distinct X509 objects");
    require(first.getKey() != nullptr, "first certificate must have a public key");
    require(second.getKey() != nullptr, "second certificate must have a public key");
    require(first.getKey()->getPublicKey() != second.getKey()->getPublicKey(),
           "certificate instances must own distinct EVP_PKEY objects");

    // Replacing one instance must not modify the other
    first.setDERData(secondFixture.certificate.der);
    require(first.isValid(), "first certificate must remain valid after replacement");
    require(second.isValid(), "second certificate must remain valid after first replacement");
    require(second.getDERData() == secondFixture.certificate.der, "second certificate must remain unchanged");

    // Invalidate replacement of first. Previous valid state must remain intact while second remains completely independent
    expectThrows([&first] { first.setDERData(ByteVector{0x01, 0x02, 0x03}); }, "invalid replacement of first certificate");
    require(first.isValid(), "failed replacement must preserve first certificate");
    require(second.isValid(), "failed replacement of first must not affect second");
    require(second.getDERData() == secondFixture.certificate.der, "second certificate DER must remain unchanged");

    log::pass("Multiple certificate instances remain fully independent.");
}

// ==============================================
// Move semantics
// ==============================================

void testMoveConstruction()
{
    log::section("X509V3Certificate : move construction");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate original(fixture.certificate.der);

    X509 *originalX509 = original.getX509();
    require(originalX509 != nullptr, "source certificate must initially own X509");

    X509V3Certificate moved(std::move(original));
    require(moved.isValid(), "move destination must remain valid");
    require(moved.getDERData() == fixture.certificate.der, "move destination must preserve DER");
    require(moved.getX509() == originalX509, "move must transfer X509 ownership");
    require(!original.isValid(), "moved-from object must be invalid");
    require(original.getX509() == nullptr, "moved-from object must not retain X509");

    log::pass("Move construction preserves ownership correctly.");
}

void testMoveAssignment()
{
    log::section("X509V3Certificate : move assignment");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate source(fixture.certificate.der);
    X509V3Certificate destination;
    destination = std::move(source);
    require(destination.isValid(), "move-assignment destination must be valid");
    require(destination.getDERData() == fixture.certificate.der, "move-assignment destination must preserve DER");
    require(!source.isValid(), "move-assignment source must be invalid");
    require(source.getX509() == nullptr, "move-assignment source must not retain X509");

    log::pass("Move assignment preserves ownership correctly.");
}

// ==============================================
// DER input / replacement
// ==============================================

void testSetDERData()
{
    log::section("X509V3Certificate : setDERData");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate;
    require(!certificate.isValid(), "default certificate must initially be invalid");

    certificate.setDERData(fixture.certificate.der);
    require(certificate.isValid(), "setDERData must initialize certificate");
    require(certificate.getDERData() == fixture.certificate.der, "setDERData must preserve DER");

    log::pass("setDERData successfully initialized certificate.");
}

void testSetDERDataString()
{
    log::section("X509V3Certificate : binary std::string input");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    const std::string binaryDER(reinterpret_cast<const char *>(fixture.certificate.der.data()),
        fixture.certificate.der.size());

    X509V3Certificate certificate(binaryDER);
    require(certificate.isValid(), "binary std::string certificate must parse");
    require(certificate.getDERData() == fixture.certificate.der, "binary string input must preserve exact bytes");

    log::pass("Binary std::string DER handling succeeded.");
}

void testTransactionalReplacement()
{
    log::section("X509V3Certificate : transactional replacement");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(fixture.certificate.der);

    const ByteVector originalDER = certificate.getDERData();
    const ByteVector malformed = {0x01, 0x02, 0x03};

    expectThrows([&certificate, &malformed] { certificate.setDERData(malformed); }, "replacing valid certificate with malformed DER");
    require(certificate.isValid(), "failed replacement must preserve old certificate");
    require(certificate.getDERData() == originalDER, "failed replacement must preserve original DER");
    require(certificate.getVersion() == 2, "old certificate must remain fully usable after failure");

    log::pass("Failed replacement correctly preserved prior state.");
}

void testLargeMalformedInput()
{
    log::section("X509V3Certificate : malformed large input");

    const ByteVector malformed(4096, 0xAA);

    expectThrows([&malformed] { X509V3Certificate certificate(malformed); }, "4096-byte malformed certificate");

    log::pass("Large malformed DER correctly rejected.");
}

// ==============================================
// PublicKey ownership tests
// ==============================================

void testPublicKeyOwnership()
{
    log::section("PublicKey : ownership and replacement");

    EVPKeyPtr firstKey = generateECKey(NID_X9_62_prime256v1);
    EVPKeyPtr secondKey = generateECKey(NID_X9_62_prime256v1);

    EVP_PKEY *firstRaw  = firstKey.release();
    EVP_PKEY *secondRaw = secondKey.release();

    PublicKey publicKey(firstRaw);
    require(publicKey.getPublicKey() == firstRaw, "PublicKey must take ownership of supplied EVP_PKEY");

    publicKey.setPublicKey(secondRaw);
    require(publicKey.getPublicKey() == secondRaw, "setPublicKey must replace owned EVP_PKEY");

    publicKey.setPublicKey(nullptr);
    require(publicKey.getPublicKey() == nullptr, "setPublicKey(nullptr) must clear the key");

    log::pass("PublicKey ownership and replacement validated.");
}

void testPublicKeyInstancesAreIndependent()
{
    log::section("PublicKey : independent instances");

    EVPKeyPtr firstRaw = generateECKey(NID_X9_62_prime256v1);
    EVPKeyPtr secondRaw = generateECKey(NID_X9_62_prime256v1);

    PublicKey first(firstRaw.release());
    PublicKey second(secondRaw.release());

    require(first.getPublicKey() != nullptr, "first PublicKey must contain EVP_PKEY");
    require(second.getPublicKey() != nullptr, "second PublicKey must contain EVP_PKEY");
    require(first.getPublicKey() != second.getPublicKey(),
           "different PublicKey instances must own different EVP_PKEY objects");

    EVP_PKEY *secondKey = second.getPublicKey();
    first.setPublicKey(nullptr);

    require(first.getPublicKey() == nullptr, "clearing first PublicKey must clear only first instance");
    require(second.getPublicKey() == secondKey, "clearing first PublicKey must not affect second instance");

    log::pass("PublicKey instances remain independent.");
}

// ==============================================
// X509V3Certificate : cryptographic verification
// ==============================================

void testCertificateVerification()
{
    log::section("X509V3Certificate : certificate signature verification");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(fixture.certificate.der);

    const auto certificateKey = certificate.getKey();
    require(certificate.verify(certificateKey), "self-signed certificate must verify with its own public key");

    log::pass("Self-signature verification succeeded.");
}

void testCertificateVerificationWithWrongKey()
{
    log::section("X509V3Certificate : wrong issuer key rejection");

    const CertificateFixture certificateFixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    const CertificateFixture wrongKeyFixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(certificateFixture.certificate.der);

    const auto wrongKey = wrongKeyFixture.certificate.publicKey;
    require(!certificate.verify(wrongKey), "certificate must not verify with unrelated public key");

    log::pass("Unrelated issuer key correctly rejected.");
}

void testCertificateVerificationNullKey()
{
    log::section("X509V3Certificate : null issuer key handling");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(fixture.certificate.der);
    expectThrows<std::invalid_argument>([&certificate] { certificate.verify(nullptr); }, "certificate.verify(nullptr)");

    log::pass("Null issuer key correctly rejected.");
}

// ==============================================
// Exact DER / ASN.1 extraction
// ==============================================

void testDERComponentExactEncoding()
{
    log::section("X509V3Certificate : exact DER component encoding");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(fixture.certificate.der);
    X509 *x509 = certificate.getX509();
    require(x509 != nullptr, "underlying X509 must not be null");

    // TBSCertificate
    const int expectedTbsLength = i2d_re_X509_tbs(x509, nullptr);
    require(expectedTbsLength > 0, "i2d_re_X509_tbs must return a positive length");

    ByteVector expectedTbs(static_cast<std::size_t>(expectedTbsLength));
    unsigned char *tbsCursor = expectedTbs.data();

    const int encodedTbsLength = i2d_re_X509_tbs(x509, &tbsCursor);
    require(encodedTbsLength == expectedTbsLength, "i2d_re_X509_tbs returned inconsistent length");
    require(certificate.getTBSCertificateDER() == expectedTbs,
           "getTBSCertificateDER must exactly match OpenSSL DER encoding");

    // SubjectPublicKeyInfo
    X509_PUBKEY *publicKey = X509_get_X509_PUBKEY(x509);
    require(publicKey != nullptr, "certificate must contain SubjectPublicKeyInfo");

    const int expectedSpkiLength = i2d_X509_PUBKEY(publicKey, nullptr);
    require(expectedSpkiLength > 0, "i2d_X509_PUBKEY must return a positive length");

    ByteVector expectedSpki(static_cast<std::size_t>(expectedSpkiLength));
    unsigned char *spkiCursor = expectedSpki.data();

    const int encodedSpkiLength = i2d_X509_PUBKEY(publicKey, &spkiCursor);
    require(encodedSpkiLength == expectedSpkiLength, "i2d_X509_PUBKEY returned inconsistent length");
    require(certificate.getSubjectPublicKeyInfoDER() == expectedSpki,
           "getSubjectPublicKeyInfoDER must exactly match OpenSSL DER encoding");

    // SignatureValue
    const ASN1_BIT_STRING *signature     = nullptr;
    const X509_ALGOR *signatureAlgorithm = nullptr;

    X509_get0_signature(&signature, &signatureAlgorithm, x509);
    require(signature != nullptr, "certificate signature BIT STRING must not be null");
    require(signature->data != nullptr, "certificate signature data must not be null");
    require(signature->length > 0, "certificate signature must not be empty");

    const ByteVector expectedSignature(signature->data, signature->data + signature->length);
    require(certificate.getSignatureValue() == expectedSignature,
           "getSignatureValue must exactly match X509 signature BIT STRING");

    log::pass("TBS, SPKI and signature DER extraction validated exactly.");
}

void testSerialNumberEncoding()
{
    log::section("X509V3Certificate : serial number encoding");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(fixture.certificate.der);
    X509 *x509 = certificate.getX509();
    require(x509 != nullptr, "underlying X509 must not be null");

    const ASN1_INTEGER *serial = X509_get0_serialNumber(x509);
    require(serial != nullptr, "certificate serial number must not be null");
    require(serial->data != nullptr, "certificate serial number data must not be null");
    require(serial->length > 0, "certificate serial number must not be empty");

    const ByteVector expected(serial->data, serial->data + serial->length);
    require(certificate.getSerialNumber() == expected, "getSerialNumber must return the ASN.1 INTEGER value bytes");

    log::pass("Serial number extraction matches OpenSSL exactly.");
}

// ==============================================
// DUOX validator tests
// ==============================================

void testDUOXParse()
{
    log::section("DUOXCertificateValidator : parse");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    const duox::ValidatedCertificate result = duox::DUOXCertificateValidator::parse(fixture.certificate.der);

    require(result.certificate.isValid(), "validated certificate must contain valid X509V3Certificate");
    require(result.publicKey != nullptr, "validated certificate must expose public key");
    require(result.publicKey->getPublicKey() != nullptr, "validated certificate public key must contain EVP_PKEY");
    require(result.curve == CurveID::NIST_P256, "parsed certificate curve must be NIST P-256");
    require(result.serialNumber == ByteVector{0x01}, "generated certificate serial must be 1");
    require(!result.hasAccessRightsExtension, "test certificate must not have DUOX access-right extension");
    require(result.accessRights.arType == 0, "default access-right arType must be zero");
    require(result.accessRights.arValue.empty(), "default access-right value must be empty");

    log::field("Validated DER size", result.certificate.getDERData().size());
    log::field("Curve", result.curve == CurveID::NIST_P256 ? std::string("NIST_P256") : std::string("other"));
    log::field("Serial", toHex(result.serialNumber));
    log::field("Has access-right extension", result.hasAccessRightsExtension);

    log::pass("DUOX single-certificate parsing succeeded.");
}

void testDUOXStructureValidation()
{
    log::section("DUOXCertificateValidator : structure validation");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    X509V3Certificate certificate(fixture.certificate.der);

    duox::DUOXCertificateValidator::validateStructure(certificate);
    duox::DUOXCertificateValidator::validateForCurve(certificate, CurveID::NIST_P256);

    log::pass("DUOX structural validation succeeded.");
    log::pass("P-256 curve validation succeeded.");
}

void testDUOXWrongCurveValidation()
{
    log::section("DUOXCertificateValidator : wrong curve rejection");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    X509V3Certificate certificate(fixture.certificate.der);

    expectThrows(
        [&certificate]
        {
            duox::DUOXCertificateValidator::validateForCurve(certificate, CurveID::BRAINPOOL_P256R1);
        },
        "P-256 certificate validated as Brainpool P-256r1");

    log::pass("Wrong curve correctly rejected.");
}

void testDUOXWrongIssuerSignature()
{
    log::section("DUOXCertificateValidator : wrong issuer signature");

    const CertificateFixture certificateFixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    const CertificateFixture wrongIssuer = createSelfSignedCertificate(NID_X9_62_prime256v1);

    X509V3Certificate certificate(certificateFixture.certificate.der);

    expectThrows(
        [&certificate, &wrongIssuer]
        {
            duox::DUOXCertificateValidator::validateSignature(certificate, wrongIssuer.certificate.publicKey);
        },
        "certificate validated against unrelated issuer key");

    log::pass("Wrong issuer correctly rejected.");
}

void testDUOXNullIssuer()
{
    log::section("DUOXCertificateValidator : null issuer");

    const auto fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    X509V3Certificate certificate(fixture.certificate.der);

    expectThrows<std::invalid_argument>(
        [&certificate] { duox::DUOXCertificateValidator::validateSignature(certificate, nullptr); },
        "validateSignature with null issuer");

    log::pass("Null issuer correctly rejected.");
}

void testDUOXInvalidCertificate()
{
    log::section("DUOXCertificateValidator : malformed certificate");

    const ByteVector malformed = {0x30, 0x01, 0x00};

    expectThrows([&malformed] { duox::DUOXCertificateValidator::parse(malformed); }, "parsing malformed DUOX certificate");

    log::pass("Malformed certificate correctly rejected.");
}

void testDUOXEmptyCertificate()
{
    log::section("DUOXCertificateValidator : empty certificate");

    expectThrows<std::invalid_argument>(
        [] { duox::DUOXCertificateValidator::parse(ByteVector{}); },
        "parsing empty DUOX certificate");

    log::pass("Empty certificate correctly rejected.");
}

// ==============================================
// Certificate-chain tests
// ==============================================

void testSingleCertificateChain()
{
    log::section("DUOXCertificateValidator : one-certificate chain");

    const ChainFixture fixture = createRootAndLeafChain(NID_X9_62_prime256v1);
    const std::vector<ByteVector> certificates = {fixture.root.der};
    const duox::CertificateAccessRights caRights;

    const auto result = duox::DUOXCertificateValidator::validateChain(
        certificates, fixture.root.publicKey, CurveID::NIST_P256, caRights);

    require(result.certificateCount == 1, "single-certificate chain must contain one certificate");
    require(result.leaf.certificate.isValid(), "chain leaf must be valid");
    require(result.leaf.publicKey != nullptr, "chain leaf must expose public key");
    require(result.leaf.curve == CurveID::NIST_P256, "chain leaf must use P-256");

    log::field("Certificate count", result.certificateCount);
    log::field("Leaf DER size", result.leaf.certificate.getDERData().size());

    log::pass("One-certificate trust-anchor validation succeeded.");
}

void testTwoCertificateChain()
{
    log::section("DUOXCertificateValidator : two-certificate chain");

    const ChainFixture fixture = createRootAndLeafChain(NID_X9_62_prime256v1);

    /*
     * Chain ordering :
     *     certificates[0] = leaf
     *     certificates[1] = root
     */
    const std::vector<ByteVector> certificates = {fixture.leaf.der, fixture.root.der};
    const duox::CertificateAccessRights caRights;

    const auto result = duox::DUOXCertificateValidator::validateChain(
        certificates, fixture.root.publicKey, CurveID::NIST_P256, caRights);

    require(result.certificateCount == 2, "two-certificate chain must contain two certificates");
    require(result.leaf.certificate.isValid(), "leaf certificate must be valid");
    require(result.leaf.curve == CurveID::NIST_P256, "leaf must use P-256");
    require(result.leaf.serialNumber == ByteVector{0x02}, "leaf serial number must be 2");
    require(result.leaf.publicKey != nullptr, "leaf public key must be available");

    log::field("Certificate count", result.certificateCount);
    log::field("Leaf serial", toHex(result.leaf.serialNumber));
    log::field("Leaf public key type", result.leaf.certificate.getPublicKeyType());

    log::pass("Two-certificate chain validation succeeded.");
}

void testChainWrongRoot()
{
    log::section("DUOXCertificateValidator : wrong CA root rejection");

    const ChainFixture fixture = createRootAndLeafChain(NID_X9_62_prime256v1);
    const CertificateFixture wrongRoot = createSelfSignedCertificate(NID_X9_62_prime256v1);
    const std::vector<ByteVector> certificates = {fixture.leaf.der, fixture.root.der};
    const duox::CertificateAccessRights caRights;

    expectThrows(
        [&caRights, &certificates, &wrongRoot]
        {
            duox::DUOXCertificateValidator::validateChain(certificates, wrongRoot.certificate.publicKey,
                                                          CurveID::NIST_P256, caRights);
        },
        "chain validated using unrelated CA root key");

    log::pass("Wrong CA root correctly rejected.");
}

void testChainWrongCurve()
{
    log::section("DUOXCertificateValidator : chain curve mismatch");

    const ChainFixture fixture = createRootAndLeafChain(NID_X9_62_prime256v1);
    const std::vector<ByteVector> certificates = {fixture.leaf.der, fixture.root.der};
    const duox::CertificateAccessRights caRights;

    expectThrows(
        [&caRights, &certificates, &fixture]
        {
            duox::DUOXCertificateValidator::validateChain(
                certificates, fixture.root.publicKey, CurveID::BRAINPOOL_P256R1, caRights);
        },
        "P-256 chain validated as Brainpool");

    log::pass("Chain curve mismatch correctly rejected.");
}

void testChainEmpty()
{
    log::section("DUOXCertificateValidator : empty chain");

    const CertificateFixture root = createSelfSignedCertificate(NID_X9_62_prime256v1);
    const std::vector<ByteVector> certificates;
    const duox::CertificateAccessRights caRights;

    expectThrows(
        [&caRights, &certificates, &root]
        {
            duox::DUOXCertificateValidator::validateChain(
                certificates, root.certificate.publicKey, CurveID::NIST_P256, caRights);
        },
        "empty certificate chain");

    log::pass("Empty chain correctly rejected.");
}

void testChainTooLong()
{
    log::section("DUOXCertificateValidator : excessive chain length");

    const ChainFixture fixture = createRootAndLeafChain(NID_X9_62_prime256v1);
    const std::vector<ByteVector> certificates = {fixture.leaf.der, fixture.root.der, fixture.root.der};
    const duox::CertificateAccessRights caRights;

    expectThrows(
        [&caRights, &certificates, &fixture]
        {
            duox::DUOXCertificateValidator::validateChain(
                certificates, fixture.root.publicKey, CurveID::NIST_P256, caRights);
        },
        "three-certificate DUOX chain");

    log::pass("Excessive chain length correctly rejected.");
}

void testChainMalformedIntermediate()
{
    log::section("DUOXCertificateValidator : malformed chain member");

    const ChainFixture fixture = createRootAndLeafChain(NID_X9_62_prime256v1);
    const std::vector<ByteVector> certificates = {fixture.leaf.der, ByteVector{0x01, 0x02, 0x03}};
    const duox::CertificateAccessRights caRights;

    expectThrows(
        [&caRights, &certificates, &fixture]
        {
            duox::DUOXCertificateValidator::validateChain(
                certificates, fixture.root.publicKey, CurveID::NIST_P256, caRights);
        },
        "malformed second certificate in chain");

    log::pass("Malformed chain member correctly rejected.");
}

// ==============================================
// Access rights
// ==============================================

void testEffectiveAccessRightsZero()
{
    log::section("DUOXCertificateValidator : effective access rights");

    duox::CertificateAccessRights certificateRights;
    duox::CertificateAccessRights caRootRights;

    certificateRights.arType  = 0x01;
    certificateRights.arValue = ByteVector{
        0x01, 0x02, 0x03, // AID
        0x00, 0x00        // No permissions
    };

    caRootRights.arType  = 0x01;
    caRootRights.arValue = ByteVector{
        0x01, 0x02, 0x03, // Same AID
        0x00, 0x00        // No permissions
    };

    const auto effective = duox::DUOXCertificateValidator::calculateEffectiveAccessRights(certificateRights, caRootRights);

    require(effective.arType == 0x01, "effective access-right type must remain AID-based");
    require(effective.arValue == certificateRights.arValue, "zero permissions must remain zero after restriction");

    log::pass("Zero-right calculation is deterministic.");
}

void testEffectiveAccessRightsIntersection()
{
    log::section("DUOXCertificateValidator : effective access rights");

    duox::CertificateAccessRights certificateRights;
    duox::CertificateAccessRights caRootRights;

    // ARType 0x01: 3-byte AID followed by a 2-byte ACMap.
    certificateRights.arType  = 0x01;
    certificateRights.arValue = ByteVector{
        0x01, 0x02, 0x03, // AID
        0x0F, 0x00        // ACMap: certificate permissions
    };

    caRootRights.arType  = 0x01;
    caRootRights.arValue = ByteVector{
        0x01, 0x02, 0x03, // Matching AID
        0x05, 0x00        // ACMap: CA-root permissions
    };

    const auto effective = duox::DUOXCertificateValidator::calculateEffectiveAccessRights(certificateRights, caRootRights);

    require(effective.arType == 0x01, "effective access-right type must remain AID-based");
    require(effective.arValue.size() == 5U, "effective access-right payload must remain five bytes");


    require(effective.arValue[0] == 0x01 && effective.arValue[1] == 0x02 && effective.arValue[2] == 0x03,
           "effective access rights must preserve the AID");
    // 0x0F & 0x05 = 0x05
    require(effective.arValue[3] == 0x05 && effective.arValue[4] == 0x00,
           "effective ACMap must be the intersection of certificate and CA-root rights");

    log::pass("Effective access-right calculation validated.");
}

// ==============================================
// EC curve abstraction tests
// ==============================================

void testP256CurveAbstraction()
{
    log::section("DUOX / OpenSSL : P-256 curve abstraction");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    X509V3Certificate certificate(fixture.certificate.der);
    require(certificate.getPublicKeyType() == EVP_PKEY_EC, "P-256 certificate must contain an EC public key");
    require(certificate.getPublicKeyCurveNID() == NID_X9_62_prime256v1, "P-256 certificate must report prime256v1");

    duox::DUOXCertificateValidator::validateForCurve(certificate, CurveID::NIST_P256);

    const auto parsed = duox::DUOXCertificateValidator::parse(fixture.certificate.der);
    require(parsed.curve == CurveID::NIST_P256, "P-256 must map to CurveID::NIST_P256");

    log::pass("P-256 curve abstraction validated.");
}

void testBrainpoolSupport()
{
    log::section("DUOX / OpenSSL : Brainpool P-256r1 support");

    if (!canGenerateCurve(NID_brainpoolP256r1))
        throw TestSkipped("OpenSSL runtime cannot generate Brainpool P-256r1");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_brainpoolP256r1);
    X509V3Certificate certificate(fixture.certificate.der);
    require(certificate.getPublicKeyType() == EVP_PKEY_EC, "Brainpool certificate must contain EC key");
    require(certificate.getPublicKeyCurveNID() == NID_brainpoolP256r1,
        "Brainpool certificate must report Brainpool P-256r1");

    duox::DUOXCertificateValidator::validateStructure(certificate);
    duox::DUOXCertificateValidator::validateForCurve(certificate, CurveID::BRAINPOOL_P256R1);

    const auto parsed = duox::DUOXCertificateValidator::parse(fixture.certificate.der);
    require(parsed.curve == CurveID::BRAINPOOL_P256R1, "parsed Brainpool certificate must report Brainpool curve");
    require(parsed.publicKey != nullptr, "Brainpool parsed public key must not be null");

    EVP_PKEY *evpPublicKey = parsed.publicKey->getPublicKey();
    require(evpPublicKey != nullptr, "Brainpool PublicKey must contain EVP_PKEY");

    const ByteVector publicPoint = getUncompressedPublicPoint(evpPublicKey);
    require(publicPoint.size() == 65, "Brainpool P-256r1 uncompressed point must be 65 bytes");
    require(publicPoint[0] == 0x04, "Brainpool public key must use uncompressed point format");

    log::field("Curve NID", certificate.getPublicKeyCurveNID());
    log::field("Public point size", publicPoint.size());
    log::field("Public point prefix", toHex(ByteVector{publicPoint[0]}));

    log::pass("Brainpool P-256r1 support validated successfully.");
}

// ==============================================
// EC public-point encoding tests
// ==============================================

void testECUncompressedPublicPoint()
{
    log::section("EC public key : uncompressed point validation");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    X509V3Certificate certificate(fixture.certificate.der);

    const auto publicKey = certificate.getKey();
    require(publicKey != nullptr, "certificate must expose a public key");

    EVP_PKEY *evpKey = publicKey->getPublicKey();
    require(evpKey != nullptr, "PublicKey must contain EVP_PKEY");

    const ByteVector publicPoint = getUncompressedPublicPoint(evpKey);

    // P-256 : 0x04 || X (32 bytes) || Y (32 bytes)
    require(publicPoint.size() == 65, "P-256 uncompressed public point must contain 65 bytes");
    require(publicPoint.front() == 0x04, "EC public point must use uncompressed-point format");

    log::pass("EC public point size/prefix validation succeeded.");
}

// ==============================================
// Diagnostics
// ==============================================

void testCertificateFixtureDiagnostics()
{
    log::section("Diagnostic : generated DUOX P-256 certificate");

    const CertificateFixture fixture = createSelfSignedCertificate(NID_X9_62_prime256v1);
    X509V3Certificate certificate(fixture.certificate.der);

    log::field("DER length", certificate.getDERData().size());
    log::field("Version", static_cast<int>(certificate.getVersion()));
    log::field("Public key type", certificate.getPublicKeyType());
    log::field("Curve", certificate.getPublicKeyCurveNID());
    log::field("Signature algorithm", certificate.getSignatureAlgorithmNID());
    log::field("Serial", toHex(certificate.getSerialNumber()));
    log::field("TBS length", certificate.getTBSCertificateDER().size());
    log::field("SPKI length", certificate.getSubjectPublicKeyInfoDER().size());
    log::field("Signature length", certificate.getSignatureValue().size());

    const ByteVector &der = certificate.getDERData();
    const std::size_t prefixLength = std::min<std::size_t>(der.size(), 16);
    const ByteVector prefix(der.begin(), der.begin() + prefixLength);

    log::field("DER prefix", toHex(prefix));

    log::info("Full OpenSSL certificate dump follows :");

    printCertificate(certificate.getDERData());
}

} // namespace

int main()
{
    log::banner("LLA DUOX / X.509 CERTIFICATE TEST SUITE");
    log::field("OpenSSL", OpenSSL_version(OPENSSL_VERSION));

    TestSuite suite("LLA DUOX / X.509 CERTIFICATE");

#define ADD_TEST(function) suite.add(#function, function)

    // X509V3Certificate : input / lifecycle / representation
    ADD_TEST(testEmptyCertificate);
    ADD_TEST(testEmptyStringCertificate);
    ADD_TEST(testInvalidCertificate);
    ADD_TEST(testTrailingData);
    ADD_TEST(testValidCertificate);
    ADD_TEST(testMultipleCertificateInstances);
    ADD_TEST(testMoveConstruction);
    ADD_TEST(testMoveAssignment);
    ADD_TEST(testSetDERData);
    ADD_TEST(testSetDERDataString);
    ADD_TEST(testTransactionalReplacement);
    ADD_TEST(testLargeMalformedInput);

    // PublicKey ownership
    ADD_TEST(testPublicKeyOwnership);
    ADD_TEST(testPublicKeyInstancesAreIndependent);

    // X509V3Certificate : cryptographic verification
    ADD_TEST(testCertificateVerification);
    ADD_TEST(testCertificateVerificationWithWrongKey);
    ADD_TEST(testCertificateVerificationNullKey);

    // X509V3Certificate : exact DER / ASN.1 extraction
    ADD_TEST(testDERComponentExactEncoding);
    ADD_TEST(testSerialNumberEncoding);

    // DUOXCertificateValidator : single certificate
    ADD_TEST(testDUOXParse);
    ADD_TEST(testDUOXStructureValidation);
    ADD_TEST(testDUOXWrongCurveValidation);
    ADD_TEST(testDUOXWrongIssuerSignature);
    ADD_TEST(testDUOXNullIssuer);
    ADD_TEST(testDUOXInvalidCertificate);
    ADD_TEST(testDUOXEmptyCertificate);

    // DUOXCertificateValidator : certificate chain
    ADD_TEST(testSingleCertificateChain);
    ADD_TEST(testTwoCertificateChain);
    ADD_TEST(testChainWrongRoot);
    ADD_TEST(testChainWrongCurve);
    ADD_TEST(testChainEmpty);
    ADD_TEST(testChainTooLong);
    ADD_TEST(testChainMalformedIntermediate);

    // DUOXCertificateValidator : access rights
    ADD_TEST(testEffectiveAccessRightsZero);
    ADD_TEST(testEffectiveAccessRightsIntersection);

    // EC curve abstraction
    ADD_TEST(testP256CurveAbstraction);
    ADD_TEST(testBrainpoolSupport);

    // EC public-point encoding
    ADD_TEST(testECUncompressedPublicPoint);

    // Diagnostics
    ADD_TEST(testCertificateFixtureDiagnostics);

#undef ADD_TEST

    return suite.run();
}

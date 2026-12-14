/**
 * \file basic_authenticate.cpp
 * \brief Real card DUOX certificate provisioning and ISOGeneralAuthenticate (ECC) integration test.
 *
 * This test intentionally remains an integration/functional test rather than a unit-test abstraction.
 * The goal is to preserve exhaustive hardware-level validation while making ownership, lifecycle, invariants
 * and diagnostics explicit
 */

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/bufferhelper.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>
#include <logicalaccess/plugins/cards/duox/duoxCertificateValidator.hpp>
#include <logicalaccess/plugins/crypto/x509V3Certificate.hpp>

#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <common/duox_test_card.hpp>
#include <common/test_reader.hpp>
#include <common/test_format.hpp>
#include <common/test_openssl.hpp>
#include <common/test_assert.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>

using namespace basic_test;

namespace
{

// ==============================================
// Configuration
// ==============================================

namespace config
{

// Safety invariant : application tests must never operate at PICC level
constexpr std::uint32_t PICC_AID = 0x000000;
constexpr std::uint32_t TEST_AID = 0x123456;

// AES keys used exclusively for card/application provisioning
constexpr std::uint8_t APPLICATION_MASTER_KEY = 0;

// DUOX ECC authentication key
constexpr std::uint8_t CARD_ECC_KEY_NO = 0;

// DUOX CA Root Key
constexpr std::uint8_t CA_ROOT_KEY_NO = 0;

// Certificate file
constexpr std::uint8_t CERTIFICATE_FILE_NO = 1;

// NIST P-256 sizes
constexpr std::size_t P256_PUBLIC_KEY_SIZE  = 65;
constexpr std::size_t P256_PRIVATE_KEY_SIZE = 32;

// DUOX certificate size limit
constexpr std::size_t DUOX_MAX_CERTIFICATE_SIZE = 880;

// Test certificate properties
constexpr unsigned int CA_VALIDITY_DAYS     = 3650;
constexpr unsigned int DEVICE_VALIDITY_DAYS = 365;

constexpr std::uint32_t CA_SERIAL     = 100;
constexpr std::uint32_t DEVICE_SERIAL = 1;

constexpr char CA_COMMON_NAME[]     = "DUOX TEST CA";
constexpr char DEVICE_COMMON_NAME[] = "DUOX TEST DEVICE";

const ByteVector CA_ISSUER{'D', 'U', 'O', 'X', ' ', 'T', 'E', 'S', 'T', ' ', 'C', 'A'};

// Certificate file access configuration
constexpr logicalaccess::DESFireAccessRights DUOX_TEST_CERTIFICATE_FILE_ACCESS_RIGHTS
    {logicalaccess::AR_FREE, logicalaccess::AR_FREE, logicalaccess::AR_FREE, logicalaccess::AR_FREE};

// ManageKeyPair configuration
constexpr std::uint16_t ECC_KEY_POLICY = (1U << 7); // ECC-based Mutual Authentication
constexpr std::uint32_t KUC_LIMIT = 0;

constexpr auto COMM_MODE = logicalaccess::CM_ENCRYPT;

constexpr std::uint8_t ACCESS_RIGHTS     = 0x0E;
constexpr std::uint16_t CA_ACCESS_RIGHTS = 0x0000;
constexpr std::uint8_t COMM_MODE_BITS    = static_cast<std::uint8_t>(COMM_MODE) << 4;
constexpr std::uint8_t ECC_WRITE_ACCESS  = ACCESS_RIGHTS | COMM_MODE_BITS;
constexpr std::uint8_t CA_WRITE_ACCESS   = ACCESS_RIGHTS | COMM_MODE_BITS;
constexpr std::uint8_t CA_READ_ACCESS    = ACCESS_RIGHTS | COMM_MODE_BITS;

constexpr std::uint8_t CA_CRL_FILE      = 0;
constexpr std::uint32_t CA_CRL_FILE_AID = PICC_AID;

} // namespace config

// ==============================================
// Test modes
// ==============================================

enum class ReaderCertificateMode
{
    WithCertA,
    WithoutCertA
};

// Select exactly one diagnostic mode per execution
constexpr ReaderCertificateMode TEST_READER_CERTIFICATE_MODE = ReaderCertificateMode::WithCertA;

// ==============================================
// Generic utilities
// ==============================================

[[noreturn]] void fail(const std::string &message)
{
    throw TestFailure(message);
}

const char *readerCertificateModeName(ReaderCertificateMode mode)
{
    switch (mode)
    {
    case ReaderCertificateMode::WithCertA: return "WITH Cert.A";
    case ReaderCertificateMode::WithoutCertA: return "WITHOUT Cert.A";
    }
    return "<invalid>";
}

bool certificateExpected(ReaderCertificateMode mode)
{
    switch (mode)
    {
    case ReaderCertificateMode::WithCertA: return true;
    case ReaderCertificateMode::WithoutCertA: return false;
    }
    fail("Invalid ReaderCertificateMode.");
}

// ============================================================================
// Test configuration validation
// ============================================================================

/** \brief Static configuration checks executed before touching the card. */
void validateTestConfiguration()
{
    require(config::TEST_AID != config::PICC_AID, "FATAL safety failure : TEST_AID must never equal PICC_AID.");
    require(config::DUOX_MAX_CERTIFICATE_SIZE > 0, "DUOX certificate size limit must be non-zero.");
    require(config::P256_PUBLIC_KEY_SIZE == 65, "Unexpected P-256 public key size configuration.");
    require(config::P256_PRIVATE_KEY_SIZE == 32, "Unexpected P-256 private key size configuration.");
    require(config::CERTIFICATE_FILE_NO != 0, "Certificate file number must not be zero for this test.");
}

// ============================================================================
// OpenSSL RAII
// ============================================================================

template <typename T, void (*Deleter)(T *)>
class OpenSSLHandle
{
  public:
    OpenSSLHandle() noexcept = default;

    explicit OpenSSLHandle(T *value) noexcept
        : value_(value)
    {
    }

    ~OpenSSLHandle()
    {
        reset();
    }

    OpenSSLHandle(const OpenSSLHandle &)            = delete;
    OpenSSLHandle &operator=(const OpenSSLHandle &) = delete;

    OpenSSLHandle(OpenSSLHandle &&other) noexcept
        : value_(other.value_)
    {
        other.value_ = nullptr;
    }

    OpenSSLHandle &operator=(OpenSSLHandle &&other) noexcept
    {
        if (this == &other)
            return *this;

        reset();

        value_       = other.value_;
        other.value_ = nullptr;

        return *this;
    }

    T *get() const noexcept
    {
        return value_;
    }

    explicit operator bool() const noexcept
    {
        return value_ != nullptr;
    }

    void reset(T *value = nullptr) noexcept
    {
        if (value_)
            Deleter(value_);
        value_ = value;
    }

  private:
    T *value_ = nullptr;
};

using EVPKey = OpenSSLHandle<EVP_PKEY, EVP_PKEY_free>;
using X509Handle = OpenSSLHandle<X509, X509_free>;
using X509ExtensionHandle = OpenSSLHandle<X509_EXTENSION, X509_EXTENSION_free>;
using EVPContext = OpenSSLHandle<EVP_PKEY_CTX, EVP_PKEY_CTX_free>;
using BIGNUMHandle = OpenSSLHandle<BIGNUM, BN_free>;
using ParamBuilderHandle = OpenSSLHandle<OSSL_PARAM_BLD, OSSL_PARAM_BLD_free>;
using ParamHandle = OpenSSLHandle<OSSL_PARAM, OSSL_PARAM_free>;

// ==============================================
// OpenSSL error handling
// ==============================================

[[noreturn]] void throwOpenSSL(const std::string &operation)
{
    fail(operation + " : " + opensslErrorString());
}

void checkOpenSSLResult(int result, const char *operation)
{
    if (result != 1)
        throwOpenSSL(operation);
}

// ==============================================
// DESFire / DUOX object acquisition
// ==============================================

std::shared_ptr<logicalaccess::DESFireChip> getDESFireChip(const std::shared_ptr<logicalaccess::Chip> &chip)
{
    requireNonNull(chip, "Chip is null.");
    auto desfireChip = std::dynamic_pointer_cast<logicalaccess::DESFireChip>(chip);
    requireNonNull(desfireChip, "DESFireChip is null.");
    return desfireChip;
}

// ==============================================
// DESFire state validation
// ==============================================

void assertCurrentAid(const std::shared_ptr<logicalaccess::Chip> &chip, std::uint32_t expectedAid)
{
    const auto desfireChip = getDESFireChip(chip);
    const auto crypto      = desfireChip->getCrypto();

    if (!crypto)
        fail("DESFire crypto context is unavailable.");

    if (crypto->d_currentAid != expectedAid)
    {
        std::ostringstream message;
        message << "Wrong current AID. Expected " << formatAid(expectedAid)
                << ", actual " << formatAid(crypto->d_currentAid);
        fail(message.str());
    }
}

void assertTestApplicationSafety()
{
    require(config::TEST_AID != config::PICC_AID, "Safety failure : test application must never target PICC level.");
}

// ==============================================
// ==============================================
// P-256 key helpers
// ==============================================

void assertP256PublicKey(const ByteVector &key, const char *description)
{
    require(key.size() == config::P256_PUBLIC_KEY_SIZE, std::string(description) + " must contain exactly 65 bytes.");
    require(key.front() == 0x04U, std::string(description) + " must be an uncompressed EC point.");
}

void assertPublicKeysEqual(const ByteVector &actual, const ByteVector &expected, const char *errorMessage)
{
    assertP256PublicKey(actual, "Actual public key");
    assertP256PublicKey(expected, "Expected public key");

    require(actual == expected, errorMessage);
}

EVPKey generateP256Key()
{
    EVP_PKEY_CTX *rawContext = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr);

    if (!rawContext)
        throwOpenSSL("EVP_PKEY_CTX_new_id");

    EVPContext context(rawContext);

    checkOpenSSLResult(EVP_PKEY_keygen_init(context.get()),
        "EVP_PKEY_keygen_init");
    checkOpenSSLResult(EVP_PKEY_CTX_set_ec_paramgen_curve_nid(context.get(), NID_X9_62_prime256v1),
        "EVP_PKEY_CTX_set_ec_paramgen_curve_nid");

    EVP_PKEY *rawKey = nullptr;
    checkOpenSSLResult(EVP_PKEY_keygen(context.get(), &rawKey),
        "EVP_PKEY_keygen");

    return EVPKey(rawKey);
}

void assertP256EVPKey(EVP_PKEY *key, const char *description)
{
    require(key != nullptr, std::string(description) + " is null.");
    require(EVP_PKEY_base_id(key) == EVP_PKEY_EC, std::string(description) + " is not an EC key.");

    std::array<char, 80> group{};
    std::size_t groupLength = 0;

    checkOpenSSLResult(EVP_PKEY_get_utf8_string_param(key, OSSL_PKEY_PARAM_GROUP_NAME, group.data(), group.size(), &groupLength),
                       "EVP_PKEY_get_utf8_string_param(group)");

    require(std::string(group.data(), groupLength) == "prime256v1", std::string(description) + " is not a P-256 key.");
}

ByteVector extractP256PublicKey(EVP_PKEY *key)
{
    assertP256EVPKey(key, "EC key");

    std::size_t length = 0;

    checkOpenSSLResult(EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, nullptr, 0, &length),
                       "EVP_PKEY_get_octet_string_param(size)");

    require(length == config::P256_PUBLIC_KEY_SIZE, "Unexpected P-256 public key size.");

    ByteVector result(length);
    checkOpenSSLResult(EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, result.data(), result.size(), &length),
                       "EVP_PKEY_get_octet_string_param(public)");

    require(length == result.size(), "Unable to extract complete P-256 public key.");

    assertP256PublicKey(result, "Extracted P-256 public key");

    return result;
}

ByteVector extractP256PrivateKey(EVP_PKEY *key)
{
    assertP256EVPKey(key, "EC key");

    BIGNUM *rawPrivateKey = nullptr;
    checkOpenSSLResult(EVP_PKEY_get_bn_param(key, OSSL_PKEY_PARAM_PRIV_KEY, &rawPrivateKey),
        "EVP_PKEY_get_bn_param(private)");

    BIGNUMHandle privateKey(rawPrivateKey);
    require(BN_num_bytes(privateKey.get()) <= static_cast<int>(config::P256_PRIVATE_KEY_SIZE),
            "P-256 private key is larger than 32 bytes.");

    ByteVector result(config::P256_PRIVATE_KEY_SIZE, 0);

    const int written = BN_bn2binpad(privateKey.get(), result.data(), static_cast<int>(result.size()));
    require(written == static_cast<int>(result.size()), "Unable to serialize P-256 private key.");

    return result;
}

EVPKey makeP256PublicKey(const ByteVector &publicKey)
{
    assertP256PublicKey(publicKey, "Public key");

    EVP_PKEY_CTX *rawContext = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);

    if (!rawContext)
        throwOpenSSL("EVP_PKEY_CTX_new_from_name");

    EVPContext context(rawContext);

    checkOpenSSLResult(EVP_PKEY_fromdata_init(context.get()), "EVP_PKEY_fromdata_init");

    OSSL_PARAM_BLD *rawBuilder = OSSL_PARAM_BLD_new();

    if (!rawBuilder)
        throwOpenSSL("OSSL_PARAM_BLD_new");

    ParamBuilderHandle builder(rawBuilder);

    checkOpenSSLResult(OSSL_PARAM_BLD_push_utf8_string(builder.get(), OSSL_PKEY_PARAM_GROUP_NAME, "prime256v1", 0),
                       "OSSL_PARAM_BLD_push_utf8_string(group)");

    checkOpenSSLResult(OSSL_PARAM_BLD_push_octet_string(builder.get(), OSSL_PKEY_PARAM_PUB_KEY,
        publicKey.data(), publicKey.size()), "OSSL_PARAM_BLD_push_octet_string(public)");

    OSSL_PARAM *rawParams = OSSL_PARAM_BLD_to_param(builder.get());

    if (!rawParams)
        throwOpenSSL("OSSL_PARAM_BLD_to_param");

    ParamHandle params(rawParams);

    EVP_PKEY *rawKey = nullptr;

    const int result = EVP_PKEY_fromdata(context.get(), &rawKey, EVP_PKEY_PUBLIC_KEY, params.get());
    if (result != 1)
        throwOpenSSL("EVP_PKEY_fromdata");

    return EVPKey(rawKey);
}

// ==============================================
// X.509
// ==============================================

void setCertificateValidity(X509 *certificate, unsigned int validityDays)
{
    require(certificate != nullptr, "Certificate is null.");

    if (!X509_gmtime_adj(X509_get_notBefore(certificate), -60))
        throwOpenSSL("X509_gmtime_adj(notBefore)");

    const long seconds = static_cast<long>(validityDays) * 24L * 60L * 60L;
    if (!X509_gmtime_adj(X509_get_notAfter(certificate), seconds))
        throwOpenSSL("X509_gmtime_adj(notAfter)");
}

void setCommonName(X509_NAME *name, const char *commonName)
{
    require(name != nullptr, "X509 name is null.");
    require(commonName != nullptr, "Common name is null.");

    checkOpenSSLResult(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
        reinterpret_cast<const unsigned char *>(commonName), -1, -1, 0), "X509_NAME_add_entry_by_txt(CN)");
}

void addBasicConstraints(X509 *issuer, X509 *subject, const char *value)
{
    require(subject != nullptr, "Subject certificate is null.");
    require(value != nullptr, "Basic constraints value is null.");

    X509V3_CTX context;
    X509V3_set_ctx_nodb(&context);
    X509V3_set_ctx(&context, issuer, subject, nullptr, nullptr, 0);

    X509_EXTENSION *rawExtension = X509V3_EXT_conf_nid(nullptr, &context, NID_basic_constraints, value);

    if (!rawExtension)
        throwOpenSSL("X509V3_EXT_conf_nid");

    X509ExtensionHandle extension(rawExtension);

    checkOpenSSLResult(X509_add_ext(subject, extension.get(), -1), "X509_add_ext");
}

ByteVector encodeDER(X509 *certificate)
{
    require(certificate != nullptr, "Cannot encode null X.509 certificate.");

    const int size = i2d_X509(certificate, nullptr);
    if (size <= 0)
        throwOpenSSL("i2d_X509(size)");

    ByteVector result(static_cast<std::size_t>(size));
    unsigned char *cursor = result.data();

    if (i2d_X509(certificate, &cursor) != size)
        throwOpenSSL("i2d_X509");

    return result;
}

// ==============================================
// Test Certificate Authority
// ==============================================

class TestCA
{
  public:
    static TestCA create()
    {
        TestCA ca;

        ca.privateKey_ = generateP256Key();
        ca.createCertificate();

        ca.validateOwnCertificate();

        return ca;
    }

    TestCA() = default;

    TestCA(const TestCA &)                = delete;
    TestCA &operator=(const TestCA &)     = delete;
    TestCA(TestCA &&) noexcept            = default;
    TestCA &operator=(TestCA &&) noexcept = default;

    EVP_PKEY *privateKey() const noexcept
    {
        return privateKey_.get();
    }

    ByteVector publicKey() const
    {
        ensureInitialized();
        return extractP256PublicKey(privateKey_.get());
    }

    // \brief Return the self-signed CA certificate in DER format
    ByteVector certificateDER() const
    {
        ensureInitialized();
        return encodeDER(certificate_.get());
    }

    ByteVector issueCertificate(const ByteVector &subjectPublicKey) const
    {
        ensureInitialized();
        assertP256PublicKey(subjectPublicKey, "Subject public key");

        const EVPKey subjectKey = makeP256PublicKey(subjectPublicKey);
        X509Handle certificate(X509_new());
        if (!certificate)
            throwOpenSSL("X509_new(device)");

        X509 *x509 = certificate.get();
        checkOpenSSLResult(X509_set_version(x509, 2),
            "X509_set_version(device)");
        checkOpenSSLResult(ASN1_INTEGER_set(X509_get_serialNumber(x509), config::DEVICE_SERIAL),
            "ASN1_INTEGER_set(device)");

        setCertificateValidity(x509, config::DEVICE_VALIDITY_DAYS);

        X509_NAME *caSubject = X509_get_subject_name(certificate_.get());
        require(caSubject != nullptr, "Test CA subject is unavailable.");
        checkOpenSSLResult(X509_set_issuer_name(x509, caSubject),
                           "X509_set_issuer_name(device)");

        X509_NAME *subject = X509_get_subject_name(x509);
        require(subject != nullptr, "Device certificate subject is unavailable.");

        setCommonName(subject, config::DEVICE_COMMON_NAME);
        checkOpenSSLResult(X509_set_pubkey(x509, subjectKey.get()),
                           "X509_set_pubkey(device)");

        if (X509_sign(x509, privateKey_.get(), EVP_sha256()) <= 0)
            throwOpenSSL("X509_sign(device)");

        return encodeDER(x509);
    }

  private:
    void ensureInitialized() const
    {
        require(privateKey_ && certificate_, "Test CA is not initialized.");
    }

    void createCertificate()
    {
        certificate_.reset(X509_new());

        if (!certificate_)
            throwOpenSSL("X509_new(CA)");

        X509 *certificate = certificate_.get();
        checkOpenSSLResult(X509_set_version(certificate, 2), "X509_set_version(CA)"); // X.509 v3 certificate
        // Use a deterministic serial number (this is a functional-test certificate)
        checkOpenSSLResult(ASN1_INTEGER_set(X509_get_serialNumber(certificate), config::CA_SERIAL), "ASN1_INTEGER_set(CA)");

        setCertificateValidity(certificate, config::CA_VALIDITY_DAYS);

        X509_NAME *subject = X509_get_subject_name(certificate); // Build the CA subject
        require(subject != nullptr, "CA subject is unavailable.");

        setCommonName(subject, config::CA_COMMON_NAME);
        // This is a self-signed CA, therefore issuer == subject
        checkOpenSSLResult(X509_set_issuer_name(certificate, subject), "X509_set_issuer_name(CA)");
        // The CA certificate contains the CA public key
        checkOpenSSLResult(X509_set_pubkey(certificate, privateKey_.get()), "X509_set_pubkey(CA)");

        addBasicConstraints(certificate, certificate, "critical,CA:TRUE"); // Mark this certificate as a CA
        if (X509_sign(certificate, privateKey_.get(), EVP_sha256()) <= 0) // Self-sign the CA certificate
            throwOpenSSL("X509_sign(CA)");
    }

    void validateOwnCertificate() const
    {
        const ByteVector certificate = certificateDER();

        require(!certificate.empty(),
            "Generated Test CA certificate is empty.");
        require(certificate.size() <= config::DUOX_MAX_CERTIFICATE_SIZE,
                "Generated Test CA certificate exceeds DUOX size limit.");

        logicalaccess::X509V3Certificate parsed(certificate);
        require(parsed.isValid(),
            "Generated Test CA certificate is invalid X.509.");
        require(parsed.getVersion() == 2,
                "Generated Test CA certificate is not X.509 v3.");
        require(parsed.getPublicKeyType() == EVP_PKEY_EC,
                "Generated Test CA certificate does not contain an EC key.");
        require(parsed.getPublicKeyCurveNID() == NID_X9_62_prime256v1,
                "Generated Test CA certificate is not P-256.");
    }

    EVPKey privateKey_;
    X509Handle certificate_;
};

// ==============================================
// CA verification
// ==============================================

std::shared_ptr<logicalaccess::PublicKey> makePublicKeyWrapper(const ByteVector &publicKey)
{
    assertP256PublicKey(publicKey, "CA public key");

    const EVPKey key = makeP256PublicKey(publicKey);
    EVP_PKEY *copy = EVP_PKEY_dup(key.get());

    if (!copy)
        throwOpenSSL("EVP_PKEY_dup");

    return std::make_shared<logicalaccess::PublicKey>(copy);
}

void verifyCertificateSignature(const ByteVector &certificateDER, const TestCA &ca)
{
    logicalaccess::X509V3Certificate certificate(certificateDER);
    const auto caPublicKey = makePublicKeyWrapper(ca.publicKey());
    require(certificate.verify(caPublicKey), "Certificate is not signed by Test CA.");
}

void verifyCertificatePublicKey(const ByteVector &certificateDER,
                                const ByteVector &expectedPublicKey,
                                const std::string &name)
{
    logicalaccess::X509V3Certificate certificate(certificateDER);

    require(certificate.isValid(), name + " is invalid X.509.");
    require(certificate.getVersion() == 2, name + " is not X.509 v3.");
    require(certificate.getPublicKeyType() == EVP_PKEY_EC, name + " public key is not EC.");
    require(certificate.getPublicKeyCurveNID() == NID_X9_62_prime256v1, name + " public key is not P-256.");

    EVPKey certificateKey(certificate.getEVPPublicKey());
    requireNonNull(certificateKey, name + " has no public key.");

    const EVPKey expectedKey = makeP256PublicKey(expectedPublicKey);
    require(EVP_PKEY_eq(certificateKey.get(), expectedKey.get()) == 1, name + " public key does not match expected key.");
}

void validateCertificate(const ByteVector &certificateDER, const ByteVector &expectedPublicKey,
    const TestCA &ca, const std::string &name)
{
    require(!certificateDER.empty(), name + " is empty.");
    require(certificateDER.size() <= config::DUOX_MAX_CERTIFICATE_SIZE, name + " exceeds DUOX certificate size.");

    logicalaccess::X509V3Certificate certificate(certificateDER);
    require(certificate.isValid(), name + " is invalid X.509.");

    verifyCertificatePublicKey(certificateDER, expectedPublicKey, name);

    const auto caPublicKey = makePublicKeyWrapper(ca.publicKey());

    logicalaccess::duox::CertificateAccessRights caRootRights;
    caRootRights.arType = config::CA_ACCESS_RIGHTS == 0 ? 0 : static_cast<std::uint8_t>(config::CA_ACCESS_RIGHTS);
    caRootRights.arValue = {static_cast<std::uint8_t>(config::ACCESS_RIGHTS)};

    const auto validation = logicalaccess::duox::DUOXCertificateValidator::validateChain(
        {certificateDER}, caPublicKey, logicalaccess::CurveID::NIST_P256, caRootRights);

    require(validation.certificateCount == 1U, name + " produced an unexpected DUOX certificate chain length.");

    verifyCertificateSignature(certificateDER, ca);

    log::pass(name + " contains the expected P-256 public key and is signed by Test CA.");
}

// ==============================================
// Reader authentication identity
// ==============================================

struct ReaderIdentity
{
    // The actual EVP key is retained for local verification
    EVPKey key;

    // Exact bytes passed to DUOX Part 2
    ByteVector privateKey;

    // Public key embedded in certificate
    ByteVector publicKey;

    // Cert.A supplied to DUOX Part 2 when certificate authentication is enabled
    ByteVector certificate;
};

ReaderIdentity createReaderIdentity(const TestCA &ca)
{
    ReaderIdentity identity;

    // ------------------------------------------------------------
    // Generate ONE reader key pair.
    // ------------------------------------------------------------

    log::info("Generating reader P-256 identity.");
    identity.key = generateP256Key();

    // ------------------------------------------------------------
    // Extract both halves from THE SAME EVP_PKEY.
    // ------------------------------------------------------------

    identity.privateKey = extractP256PrivateKey(identity.key.get());
    identity.publicKey  = extractP256PublicKey(identity.key.get());

    // ------------------------------------------------------------
    // Certificate contains THAT SAME public key.
    // ------------------------------------------------------------

    identity.certificate = ca.issueCertificate(identity.publicKey);

    // ------------------------------------------------------------
    // Validate the complete relationship locally.
    // ------------------------------------------------------------

    validateCertificate(identity.certificate, identity.publicKey, ca, "Reader Cert.A");
    log::pass("Reader identity created : Priv.A <-> Pub.A <-> Cert.A.");

    return identity;
}

void validateReaderIdentity(const ReaderIdentity &reader)
{
    requireNonNull(reader.key, "Reader EVP key is null.");
    require(reader.privateKey.size() == config::P256_PRIVATE_KEY_SIZE, "Reader private key must be 32 bytes.");

    assertP256PublicKey(reader.publicKey, "Reader public key");
    require(!reader.certificate.empty(), "Reader certificate is empty.");

    // Re-create the public key from the private key and make sure that it's the same public key that is inside Cert.A
    const ByteVector extractedPublicKey = extractP256PublicKey(reader.key.get());
    assertPublicKeysEqual(extractedPublicKey, reader.publicKey, "Reader key public component changed.");

    const EVPKey reconstructedPublicKey = makeP256PublicKey(reader.publicKey);
    requireNonNull(reconstructedPublicKey, "Unable to reconstruct reader public key.");

    log::pass("Reader Priv.A / Pub.A / Cert.A are internally consistent.");
}

// ==============================================
// Card ECC key
// ==============================================

ByteVector generateCardKeyPair(const std::shared_ptr<logicalaccess::DUOXCommands> &duox)
{
    requireNonNull(duox, "DUOXCommands is null.");
    log::info("Generating card ECC P-256 key pair with ManageKeyPair.");

    const ByteVector publicKey = duox->manageKeyPair(
        config::CARD_ECC_KEY_NO, logicalaccess::DUOXManageKeyPairOption::GenerateKeyPair,
        logicalaccess::CurveID::NIST_P256, config::ECC_KEY_POLICY,
        config::ECC_WRITE_ACCESS, config::KUC_LIMIT, {}, config::COMM_MODE);

    assertP256PublicKey(publicKey, "Card public key");
    log::info("Card Pub.B = " + toHex(publicKey, " "));
    log::pass("Card P-256 key pair generated.");

    return publicKey;
}

// ==============================================
// CA Root Key
// ==============================================

void installCARootKey(const std::shared_ptr<logicalaccess::DUOXCommands> &duox, const TestCA &ca)
{
    requireNonNull(duox, "DUOXCommands is null.");

    const ByteVector publicKey = ca.publicKey();
    assertP256PublicKey(publicKey, "CA public key");

    log::info("Installing Test CA as DUOX CA Root Key.");
    log::info("CA public key = " + toHex(publicKey, " "));

    // One of the most important pieces of the test :
    // CA public key installed in DUOX MUST be the public key corresponding to the private key that signed Cert.A/Cert.B
    duox->manageCARootKey(config::CA_ROOT_KEY_NO, logicalaccess::CurveID::NIST_P256,
                          config::CA_ACCESS_RIGHTS, config::CA_WRITE_ACCESS,
                          config::CA_READ_ACCESS, config::CA_CRL_FILE,
                          config::CA_CRL_FILE_AID, publicKey, config::CA_ISSUER,
                          config::COMM_MODE);

    log::pass("DUOX CA Root Key installed.");
}

// ==============================================
// Certificate file
// ==============================================

void validateCertificateFileSize(std::size_t size)
{
    require(size > 0, "Certificate file size must be greater than zero.");
    require(size <= config::DUOX_MAX_CERTIFICATE_SIZE, "Certificate file size exceeds DUOX certificate limit.");
}

void createCertificateFile(const std::shared_ptr<logicalaccess::DESFireCommands> &desfire, std::size_t size)
{
    requireNonNull(desfire, "DESFireCommands is null.");
    validateCertificateFileSize(size);

    log::info("Creating StandardData certificate file.");

    desfire->createStdDataFile(config::CERTIFICATE_FILE_NO, logicalaccess::CM_PLAIN,
                               config::DUOX_TEST_CERTIFICATE_FILE_ACCESS_RIGHTS,
                               static_cast<unsigned int>(size));

    log::pass("Certificate file created.");
}


void writeCertificate(const std::shared_ptr<logicalaccess::DESFireCommands> &desfire, const ByteVector &certificate)
{
    requireNonNull(desfire, "DESFireCommands is null.");
    require(!certificate.empty(), "Certificate cannot be empty.");
    validateCertificateFileSize(certificate.size());

    log::info("Writing certificate to StandardData file.");
    desfire->writeData(config::CERTIFICATE_FILE_NO, 0, certificate, logicalaccess::CM_PLAIN);
    log::pass("Certificate written to card.");
}

ByteVector readCertificateFile(const std::shared_ptr<logicalaccess::DESFireCommands> &desfire,
                    std::uint8_t fileNo, std::size_t size, logicalaccess::EncryptionMode communicationMode)
{
    requireNonNull(desfire, "DESFireCommands is null.");

    require(size > 0, "Certificate read size must be greater than zero.");
    log::info("Reading certificate from StandardData file.");

    const ByteVector certificate = desfire->readData(fileNo, 0, static_cast<unsigned int>(size), communicationMode);
    require(certificate.size() == size, "Certificate file returned an unexpected number of bytes.");
    log::pass("Certificate read from StandardData file.");

    return certificate;
}

void storeCardCertificate(const std::shared_ptr<logicalaccess::DESFireCommands> &desfire, const ByteVector &certificate)
{
    requireNonNull(desfire, "DESFireCommands is null.");
    require(!certificate.empty(), "Card certificate cannot be empty.");

    validateCertificateFileSize(certificate.size());

    createCertificateFile(desfire, certificate.size());
    writeCertificate(desfire, certificate);

    const ByteVector readBack = readCertificateFile(desfire, config::CERTIFICATE_FILE_NO,
        certificate.size(), logicalaccess::CM_PLAIN);
    require(readBack == certificate, "Certificate read-back differs from certificate written to card.");

    log::pass("Card Cert.B read-back matches exactly.");
    log::taggedField("CERTIFICATE FILE", "FileNo", hexValue(config::CERTIFICATE_FILE_NO));
    log::taggedField("CERTIFICATE FILE", "Size", std::to_string(readBack.size()) + " bytes");
    log::taggedField("CERTIFICATE FILE", "Data", toHex(readBack, " "));
}

// ==============================================
// Card certificate
// ==============================================

ByteVector createCardCertificate(const TestCA &ca, const ByteVector &cardPublicKey)
{
    log::info("Creating Cert.B.");
    assertP256PublicKey(cardPublicKey, "Card public key");

    const ByteVector certificate = ca.issueCertificate(cardPublicKey);
    validateCertificate(certificate, cardPublicKey, ca, "Card Cert.B");
    log::pass("Card Cert.B created.");

    return certificate;
}

// ============================================================================
// ==============================================
// ISOGeneralAuthenticate
// ==============================================

void authenticateECCPart1(const std::shared_ptr<logicalaccess::DUOXCommands> &duox, ReaderCertificateMode mode)
{
    requireNonNull(duox, "DUOXCommands is null.");

    log::info("ISOGeneralAuthenticate Part 1.");
    log::info(std::string("Reader certificate mode : ") + readerCertificateModeName(mode));

    // Card side : CA Root Key + Card ECC key + Card certificate file.
    // Mutual authentication is requested.

    duox->isoGeneralAuthenticatePart1(config::CA_ROOT_KEY_NO, 0, logicalaccess::CurveID::NIST_P256, true,
        certificateExpected(mode), config::CERTIFICATE_FILE_NO, config::CARD_ECC_KEY_NO);

    log::pass("ISOGeneralAuthenticate Part 1 completed.");
}

void authenticateECCPart2(const std::shared_ptr<logicalaccess::DUOXCommands> &duox,
                          const ReaderIdentity &reader, ReaderCertificateMode mode)
{
    requireNonNull(duox, "DUOXCommands is null.");
    log::info("ISOGeneralAuthenticate Part 2.");
    validateReaderIdentity(reader);

    switch (mode)
    {
    case ReaderCertificateMode::WithCertA:
    {
        require(!reader.certificate.empty(), "WITH Cert.A selected, but reader certificate is empty.");
        log::info("Part 2 mode : sending Priv.A + Cert.A.");
        log::info("Cert.A size = " + std::to_string(reader.certificate.size()));
        duox->isoGeneralAuthenticatePart2(reader.privateKey, reader.certificate);
        log::pass("ISOGeneralAuthenticate Part 2 completed WITH Cert.A.");

        return;
    }
    case ReaderCertificateMode::WithoutCertA:
    {
        log::info("Part 2 mode : sending Priv.A WITHOUT Cert.A.");

        // The current DUOX API represents an absent station certificate with an empty ByteVector
        const ByteVector noCertificate;
        duox->isoGeneralAuthenticatePart2(reader.privateKey, noCertificate);
        log::pass("ISOGeneralAuthenticate Part 2 completed WITHOUT Cert.A.");
        return;
    }
    }
    fail("Invalid ReaderCertificateMode.");
}

// ==============================================
// Full ISOGeneralAuthenticate test
// ==============================================

/**
 * \brief 9-step scenario : software CA, on-card key pair and certificate (Cert.B), CA Root Key installation,
 * then ISOGeneralAuthenticate Part 1 / Part 2 with or without the reader certificate (Cert.A).
 */
void runISOGeneralAuthenticateTest(
    const std::shared_ptr<logicalaccess::DESFireCommands> &desfire,
    const std::shared_ptr<logicalaccess::DUOXCommands> &duox,
    const std::shared_ptr<logicalaccess::Chip> &chip, ReaderCertificateMode mode)
{
    log::section(std::string("DUOX ISO GENERAL AUTHENTICATE - ") + readerCertificateModeName(mode));
    assertCurrentAid(chip, config::TEST_AID);

    log::step(1, 9, "Create software CA");

    log::info("Creating software Test CA.");

    const TestCA ca = TestCA::create();

    log::info("CA Pub = " + toHex(ca.publicKey(), " "));
    log::pass("Software Test CA created.");

    log::step(2, 9, "Generate card Priv.B / Pub.B");

    const ByteVector cardPublicKey = generateCardKeyPair(duox);

    log::step(3, 9, "Create and locally validate Cert.B");

    const ByteVector cardCertificate = createCardCertificate(ca, cardPublicKey);

    log::step(4, 9, "Install same CA public key into card");

    installCARootKey(duox, ca);

    log::step(5, 9, "Store and read back Cert.B");

    storeCardCertificate(desfire, cardCertificate);

    log::step(6, 9, "Create local reader Priv.A / Pub.A / Cert.A");

    const ReaderIdentity reader = createReaderIdentity(ca);

    validateReaderIdentity(reader);
    log::info("Cert.A size = " + std::to_string(reader.certificate.size()));
    log::info("Pub.A = " + toHex(reader.publicKey, " "));

    log::step(7, 9, "Start ECC authentication");

    authenticateECCPart1(duox, mode);

    log::step(8, 9, "Authenticate reader using local certificate");

    authenticateECCPart2(duox, reader, mode);

    log::step(9, 9, "Make sure authentication didn't move us to another AID");

    assertCurrentAid(chip, config::TEST_AID);

    if (certificateExpected(mode))
    {
        log::pass("DUOX certificate-based mutual authentication succeeded WITH Cert.A.");
    }
    else
    {
        log::pass("DUOX authentication succeeded WITHOUT Cert.A.");
    }
}


// ============================================================================
// Test application lifecycle
// ============================================================================

constexpr duoxtest::CardPreparationMode CARD_PREPARATION_MODE = duoxtest::CardPreparationMode::EraseCard;

duoxtest::DUOXCardConfiguration createCardConfiguration()
{
    duoxtest::DUOXCardConfiguration configuration;
    configuration.preparationMode  = CARD_PREPARATION_MODE;
    configuration.testApplications = {{"ISOGeneralAuthenticate", config::TEST_AID}};
    return configuration;
}

// The caller has already prepared the PICC. Creates the dedicated application, then selects and authenticates it.
void createAndAuthenticateTestApplication(duoxtest::DUOXTestCard &card)
{
    assertTestApplicationSafety();

    card.authenticatePicc();
    card.requireApplicationAbsent(config::TEST_AID);

    log::traceOperation("Create test application " + formatAid(config::TEST_AID),
                        [&card]()
                        {
                            card.duox()->createApplication(config::TEST_AID, logicalaccess::KS_DEFAULT, 2,
                                                           logicalaccess::DF_KEY_AES);
                        });

    require(card.applicationExists(config::TEST_AID), "Test application creation could not be verified.");

    card.authenticateApplication(config::TEST_AID, config::APPLICATION_MASTER_KEY, duoxtest::makeKey(duoxtest::ZERO_AES128_KEY_HEX));

    // Current AID is now TEST_AID and the application master key is authenticated
    assertCurrentAid(card.chip(), config::TEST_AID);

    log::pass("Dedicated DUOX test application created and authenticated.");
}

// ==============================================
// Test execution
// ==============================================

/** \brief Runs the certificate provisioning and ISOGeneralAuthenticate suite (launch cleanup, tests, final cleanup). */
int runTests(duoxtest::DUOXTestCard &card)
{
    card.printSafetyPolicy({{"Reader certificate", readerCertificateModeName(TEST_READER_CERTIFICATE_MODE)},
                            {"ECC keys", "GENERATED IN TEST APPLICATION ONLY"}});

    // Establish deterministic PICC state (launch cleanup)
    card.prepare();

    // Owns the dedicated application from its creation : deleted at the end, even on failure
    duoxtest::TestApplicationCleanup cleanup(card, {config::TEST_AID}, false);

    TestSuite suite("DUOX ISO GENERAL AUTHENTICATE");
    suite.setStopOnFirstFailure(true);

    TestHooks hooks;
    hooks.afterAll = [&cleanup]() { cleanup.cleanup(); };
    suite.setHooks(hooks);

    suite.add("Create and authenticate test application",
              [&card, &cleanup]()
              {
                  log::section("TEST : APPLICATION SETUP");
                  cleanup.arm();
                  createAndAuthenticateTestApplication(card);
              });

    suite.add(std::string("ISOGeneralAuthenticate ") + readerCertificateModeName(TEST_READER_CERTIFICATE_MODE),
              [&card]()
              { runISOGeneralAuthenticateTest(card.desfire(), card.duox(), card.chip(), TEST_READER_CERTIFICATE_MODE); });

    return suite.run();
}

} // namespace

// ==============================================
// Main
// ==============================================

int main()
{
    log::banner("LLA DUOX FUNCTIONAL TEST SUITE");

    try
    {
        validateTestConfiguration();

        log::plain("Certificate / X.509 + ISOGeneralAuthenticate");
        log::field("OpenSSL", std::string(OpenSSL_version(OPENSSL_VERSION)));
        log::field("Test AID", formatAid(config::TEST_AID));
        log::field("Reader certificate", readerCertificateModeName(TEST_READER_CERTIFICATE_MODE));

        log::section("CARD CONNECTION");

        CardSession session(cardReaderName());
        session.waitForCard();

        if (!duoxtest::isDUOXCard(session.chip()))
        {
            log::info("Inserted card is not DUOX. Nothing will be modified.");
            return EXIT_SUCCESS;
        }

        log::ok("DUOX card detected.");

        duoxtest::DUOXTestCard card(session.chip(), createCardConfiguration());

        return runTests(card);
    }
    catch (const std::exception &exception) // NOSONAR - top-level handler : report any failure and exit cleanly
    {
        log::error(std::string("FATAL : ") + exception.what());
        return EXIT_FAILURE;
    }
    catch (...) // NOSONAR - top-level handler : report any failure and exit cleanly
    {
        log::error("FATAL : unknown exception.");
        return EXIT_FAILURE;
    }
}

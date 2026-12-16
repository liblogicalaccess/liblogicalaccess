#include <logicalaccess/plugins/crypto/x509V3Certificate.hpp>
#include <logicalaccess/plugins/crypto/openssl_exception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include <openssl/bn.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/x509.h>

namespace logicalaccess
{

namespace
{

using EVP_PKEY_ptr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using BIGNUM_ptr = std::unique_ptr<BIGNUM, decltype(&BN_free)>;

// \brief Consume the complete OpenSSL error queue and return a readable representation of all errors currently present
std::string opensslErrorString()
{
    std::string result;
    bool first = true;

    while (const unsigned long error = ERR_get_error())
    {
        char buffer[256] = {};
        ERR_error_string_n(error, buffer, sizeof(buffer));

        if (!first)
            result += " | ";

        result += buffer;
        first = false;
    }

    return first ? "No OpenSSL error available" : result;
}

// \brief Log and throw an OpenSSLException containing the current OpenSSL error queue.
// The queue is consumed once, before the macro, because the macro evaluates its message twice (log + throw).
[[noreturn]] void throwOpenSSLError(const char *operation)
{
    const std::string message = std::string(operation) + " : " + opensslErrorString();
    THROW_EXCEPTION_WITH_LOG(openssl::OpenSSLException, message);
}

// \brief Ensure that an X509 certificate has been initialized.
// operation names the public caller, as LOG() would only report this helper.
void ensureCertificateInitialized(const X509 *certificate, const char *operation)
{
    EXCEPTION_ASSERT_WITH_LOG(certificate != nullptr, LibLogicalAccessException,
                              std::string(operation) + " : certificate is not initialized.");
}

} // namespace

X509V3Certificate::X509V3Certificate()
    : _certificate(nullptr, X509_free)
{
}

X509V3Certificate::X509V3Certificate(const ByteVector &derData)
    : _certificate(nullptr, X509_free)
{
    setDERData(derData);
}

X509V3Certificate::X509V3Certificate(const std::string &derData)
    : _certificate(nullptr, X509_free)
{
    setDERData(derData);
}

void X509V3Certificate::setDERData(const ByteVector &derData)
{
    // Parse before modifying the current object. If parsing or allocation fails, the existing object remains unchanged
    X509Ptr parsed = parseDER(derData.data(), derData.size());

    // Copy the caller-provided DER representation before committing the new certificate
    // Throwing will leave the current certificate untouched
    std::vector<std::uint8_t> newDER(derData.begin(), derData.end());

    _derData     = std::move(newDER);
    _certificate = std::move(parsed);
}

void X509V3Certificate::setDERData(const std::string &derData)
{
    // derData is intentionally treated as binary data
    const auto *data = reinterpret_cast<const std::uint8_t *>(derData.data());

    X509Ptr parsed = parseDER(data, derData.size());

    std::vector<std::uint8_t> newDER(data, data + derData.size());

    // Commit only after potentially throwing operations
    _derData     = std::move(newDER);
    _certificate = std::move(parsed);
}

X509V3Certificate::X509Ptr X509V3Certificate::parseDER(const std::uint8_t *data, std::size_t size)
{
    // Checked first: an empty vector or string may expose a null data pointer
    EXCEPTION_ASSERT_WITH_LOG(size > 0, std::invalid_argument, "Certificate DER data is empty.");
    EXCEPTION_ASSERT_WITH_LOG(data != nullptr, std::invalid_argument, "Certificate DER data pointer is null.");

    // d2i_X509() accepts a long length. This prevent narrowing
    EXCEPTION_ASSERT_WITH_LOG(size <= static_cast<std::size_t>(std::numeric_limits<long>::max()),
                              std::invalid_argument, "Certificate DER data is too large.");

    // Need a pointer to keep the original data pointer as d2i_X509() advances the input pointer
    const unsigned char *cursor = reinterpret_cast<const unsigned char *>(data);
    X509 *rawCertificate = d2i_X509(nullptr, &cursor, static_cast<long>(size));

    if (rawCertificate == nullptr)
        throwOpenSSLError("X509V3Certificate::parseDER : d2i_X509 failed");

    // Transfer ownership so every exceptional exit automatically releases the parsed X509 object
    X509Ptr parsed{rawCertificate, X509_free};

    // A DER certificate must consume the complete supplied buffer
    const unsigned char *end = reinterpret_cast<const unsigned char *>(data) + size;
    EXCEPTION_ASSERT_WITH_LOG(cursor == end, std::invalid_argument,
                              "Certificate DER data has " + std::to_string(end - cursor) + " trailing byte(s).");

    return parsed;
}

const std::vector<std::uint8_t> &X509V3Certificate::getDERData() const noexcept
{
    return _derData;
}

std::shared_ptr<PublicKey> X509V3Certificate::getKey() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getKey");

    EVP_PKEY *key = X509_get_pubkey(_certificate.get());
    if (key == nullptr)
        throwOpenSSLError("X509V3Certificate::getKey : X509_get_pubkey failed");

    return std::make_shared<PublicKey>(key);
}

bool X509V3Certificate::verify(const std::shared_ptr<PublicKey> &issuerKey) const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::verify");

    EXCEPTION_ASSERT_WITH_LOG(issuerKey != nullptr, std::invalid_argument, "Issuer public key is null.");

    EVP_PKEY *key = issuerKey->getPublicKey();
    EXCEPTION_ASSERT_WITH_LOG(key != nullptr, std::invalid_argument, "Issuer public key is not initialized.");

    const int result = X509_verify(_certificate.get(), key);

    if (result == 1)
        return true;
    if (result == 0)
        return false;

    throwOpenSSLError("X509V3Certificate::verify : X509_verify failed");
}

X509 *X509V3Certificate::getX509() noexcept
{
    return _certificate.get();
}

const X509 *X509V3Certificate::getX509() const noexcept
{
    return _certificate.get();
}

EVP_PKEY *X509V3Certificate::getEVPPublicKey() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getEVPPublicKey");

    EVP_PKEY *key = X509_get_pubkey(_certificate.get());
    if (key == nullptr)
        throwOpenSSLError("X509V3Certificate::getEVPPublicKey : X509_get_pubkey failed");

    return key;
}

ByteVector X509V3Certificate::getSubjectPublicKeyInfoDER() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getSubjectPublicKeyInfoDER");

    X509_PUBKEY *publicKey = X509_get_X509_PUBKEY(_certificate.get());

    if (publicKey == nullptr)
        throwOpenSSLError("X509V3Certificate::getSubjectPublicKeyInfoDER : X509_get_X509_PUBKEY failed");

    const int length = i2d_X509_PUBKEY(publicKey, nullptr);

    if (length <= 0)
        throwOpenSSLError("X509V3Certificate::getSubjectPublicKeyInfoDER : i2d_X509_PUBKEY failed");

    ByteVector result(static_cast<std::size_t>(length));

    unsigned char *cursor = result.data();

    const int encodedLength = i2d_X509_PUBKEY(publicKey, &cursor);

    // The second pass must write exactly the length announced by the first one
    EXCEPTION_ASSERT_WITH_LOG(encodedLength == length, LibLogicalAccessException,
        "Unexpected SubjectPublicKeyInfo DER encoding length (" + std::to_string(encodedLength) +
          "), expected " + std::to_string(length) + ".");

    // Verify that exactly the allocated buffer was consumed
    EXCEPTION_ASSERT_WITH_LOG(cursor == result.data() + result.size(),
        LibLogicalAccessException, "Unexpected SubjectPublicKeyInfo DER cursor position.");

    return result;
}

std::int64_t X509V3Certificate::getVersion() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getVersion");

    return static_cast<std::int64_t>(X509_get_version(_certificate.get()));
}

ByteVector X509V3Certificate::getSerialNumber() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getSerialNumber");

    const ASN1_INTEGER *serial = X509_get_serialNumber(_certificate.get());
    if (serial == nullptr)
        throwOpenSSLError("X509V3Certificate::getSerialNumber : X509_get_serialNumber failed");

    BIGNUM *rawBN = ASN1_INTEGER_to_BN(serial, nullptr);
    if (rawBN == nullptr)
        throwOpenSSLError("X509V3Certificate::getSerialNumber : ASN1_INTEGER_to_BN failed");

    BIGNUM_ptr bn{rawBN, BN_free};
    EXCEPTION_ASSERT_WITH_LOG(BN_is_negative(bn.get()) == 0,
        LibLogicalAccessException, "Certificate serial number is negative.");

    const int byteLength = BN_num_bytes(bn.get());
    EXCEPTION_ASSERT_WITH_LOG(byteLength >= 0, LibLogicalAccessException, "Invalid certificate serial number.");

    ByteVector result(static_cast<std::size_t>(byteLength));

    if (byteLength == 0)
        return result;

    const int written = BN_bn2bin(bn.get(), result.data());

    EXCEPTION_ASSERT_WITH_LOG(written == byteLength,
        LibLogicalAccessException, "Unable to encode certificate serial number.");

    return result;
}

int X509V3Certificate::getSignatureAlgorithmNID() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getSignatureAlgorithmNID");

    const int nid = X509_get_signature_nid(_certificate.get());
    EXCEPTION_ASSERT_WITH_LOG(nid != NID_undef, LibLogicalAccessException, "Unknown certificate signature algorithm.");

    return nid;
}

int X509V3Certificate::getPublicKeyType() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getPublicKeyType");

    EVP_PKEY *rawKey = X509_get_pubkey(_certificate.get());
    if (rawKey == nullptr)
        throwOpenSSLError("X509V3Certificate::getPublicKeyType : X509_get_pubkey failed");

    EVP_PKEY_ptr key{rawKey, EVP_PKEY_free};
    const int type = EVP_PKEY_base_id(key.get());

    EXCEPTION_ASSERT_WITH_LOG(type != EVP_PKEY_NONE, LibLogicalAccessException, "Unknown certificate public key type.");

    return type;
}

int X509V3Certificate::getPublicKeyCurveNID() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getPublicKeyCurveNID");

    EVP_PKEY *rawKey = X509_get_pubkey(_certificate.get());
    if (rawKey == nullptr)
        throwOpenSSLError("X509V3Certificate::getPublicKeyCurveNID : X509_get_pubkey failed");

    EVP_PKEY_ptr key{rawKey, EVP_PKEY_free};

    if (EVP_PKEY_base_id(key.get()) != EVP_PKEY_EC)
        return NID_undef;

    char groupName[128]         = {};
    std::size_t groupNameLength = 0;

    const int result = EVP_PKEY_get_group_name(key.get(), groupName, sizeof(groupName), &groupNameLength);

    if (result != 1)
        throwOpenSSLError("X509V3Certificate::getPublicKeyCurveNID : EVP_PKEY_get_group_name failed");
    EXCEPTION_ASSERT_WITH_LOG(groupNameLength > 0 && groupNameLength < sizeof(groupName),
        LibLogicalAccessException, "Invalid certificate EC group name length (" + std::to_string(groupNameLength) + ").");

    // Maps the textual object name to its NID
    const int curveNID = OBJ_txt2nid(groupName);
    EXCEPTION_ASSERT_WITH_LOG(curveNID != NID_undef,
        LibLogicalAccessException, "Unknown certificate EC curve '" + std::string(groupName) + "'.");

    return curveNID;
}

ByteVector X509V3Certificate::getSignatureValue() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getSignatureValue");

    const ASN1_BIT_STRING *signature = nullptr;
    X509_get0_signature(&signature, nullptr, _certificate.get());

    EXCEPTION_ASSERT_WITH_LOG(signature != nullptr, LibLogicalAccessException, "Certificate has no signature.");

    EXCEPTION_ASSERT_WITH_LOG(signature->length >= 0, LibLogicalAccessException, "Invalid certificate signature length.");
    
    if (signature->length == 0)
        return {};
    
    EXCEPTION_ASSERT_WITH_LOG(signature->data != nullptr, LibLogicalAccessException, "Certificate signature has no data.");

    return ByteVector(signature->data, signature->data + static_cast<std::size_t>(signature->length));
}

ByteVector X509V3Certificate::getTBSCertificateDER() const
{
    ensureCertificateInitialized(_certificate.get(), "X509V3Certificate::getTBSCertificateDER");

    // Re encode the TBS structure through OpenSSL
    const int length = i2d_re_X509_tbs(_certificate.get(), nullptr);

    if (length <= 0)
        throwOpenSSLError("X509V3Certificate::getTBSCertificateDER : i2d_re_X509_tbs failed");

    ByteVector result(static_cast<std::size_t>(length));

    unsigned char *cursor = result.data();
    const int encodedLength = i2d_re_X509_tbs(_certificate.get(), &cursor);

    // The second pass must write exactly the length announced by the first one
    EXCEPTION_ASSERT_WITH_LOG(encodedLength == length, LibLogicalAccessException,
        "Unexpected TBSCertificate DER encoding length (" + std::to_string(encodedLength) +
          "), expected " + std::to_string(length) + ".");

    // Verify that exactly the allocated buffer was consumed
    EXCEPTION_ASSERT_WITH_LOG(cursor == result.data() + result.size(),
        LibLogicalAccessException, "Unexpected TBSCertificate DER cursor position.");

    return result;
}

bool X509V3Certificate::isValid() const noexcept
{
    return _certificate != nullptr;
}

} // namespace logicalaccess
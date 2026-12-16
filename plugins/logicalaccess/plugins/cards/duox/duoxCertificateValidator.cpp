#include <logicalaccess/plugins/cards/duox/duoxCertificateValidator.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <openssl/asn1.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/obj_mac.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

namespace logicalaccess
{

namespace duox
{

namespace
{

using EVP_PKEY_ptr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

constexpr const char *DUOX_AR_EXTENSION_OID = "1.3.6.1.4.1.28137.64.1";

constexpr std::size_t SERIAL_NUMBER_MAX_SIZE       = 4U;
constexpr std::size_t UNCOMPRESSED_P256_POINT_SIZE = 65U;
constexpr std::uint8_t UNCOMPRESSED_POINT_PREFIX   = 0x04U;

DUOXCertificateValidator::RevocationCheck g_revocationCheck = nullptr;

struct RawAccessRightsExtension
{
    bool present = false;
    ByteVector value;
};

RawAccessRightsExtension extractAccessRightsExtension(const X509V3Certificate &certificate)
{
    const X509 *x509 = certificate.getX509();

    EXCEPTION_ASSERT_WITH_LOG(x509 != nullptr, LibLogicalAccessException, "Certificate is not initialized.");

    RawAccessRightsExtension result;
    const int extensionCount = X509_get_ext_count(x509);

    for (int index = 0; index < extensionCount; ++index)
    {
        X509_EXTENSION *extension = X509_get_ext(x509, index);

        EXCEPTION_ASSERT_WITH_LOG(extension != nullptr,
            LibLogicalAccessException, "Unable to retrieve certificate extension #" + std::to_string(index) + ".");

        ASN1_OBJECT *object = X509_EXTENSION_get_object(extension);

        EXCEPTION_ASSERT_WITH_LOG(object != nullptr,
            LibLogicalAccessException, "Certificate extension #" + std::to_string(index) + " has no OID.");

        char oid[128]       = {};
        const int oidLength = OBJ_obj2txt(oid, sizeof(oid), object, 1);

        EXCEPTION_ASSERT_WITH_LOG(oidLength > 0,
            LibLogicalAccessException, "Unable to read OID of certificate extension #" + std::to_string(index) + ".");

        EXCEPTION_ASSERT_WITH_LOG(static_cast<std::size_t>(oidLength) < sizeof(oid), LibLogicalAccessException,
            "OID of certificate extension #" + std::to_string(index) + " is too long (" +
              std::to_string(oidLength) + " characters).");

        if (std::string(oid) != DUOX_AR_EXTENSION_OID)
        {
            // Unknown non-critical extensions are ignored by DUOX
            EXCEPTION_ASSERT_WITH_LOG(X509_EXTENSION_get_critical(extension) == 0, LibLogicalAccessException,
                "Certificate contains an unsupported critical extension (" + std::string(oid) + ").");
            continue;
        }

        EXCEPTION_ASSERT_WITH_LOG(!result.present,
            LibLogicalAccessException, "Certificate contains duplicate DUOX access-right extensions.");

        ASN1_OCTET_STRING *data = X509_EXTENSION_get_data(extension);

        EXCEPTION_ASSERT_WITH_LOG(data != nullptr,
            LibLogicalAccessException, "Unable to retrieve DUOX access-right extension data.");
        
        EXCEPTION_ASSERT_WITH_LOG(data->length > 0, LibLogicalAccessException, "DUOX access-right extension is empty.");
        
        EXCEPTION_ASSERT_WITH_LOG(data->data != nullptr,
            LibLogicalAccessException, "DUOX access-right extension data pointer is null.");

        result.present = true;
        result.value.assign(data->data, data->data + data->length);
    }

    return result;
}

CertificateAccessRights parseAccessRightsPayload(const ByteVector &payload)
{
    EXCEPTION_ASSERT_WITH_LOG(!payload.empty(), LibLogicalAccessException, "DUOX access-right extension is empty.");

    CertificateAccessRights result;
    result.arType = payload.front();
    result.arValue.assign(payload.begin() + 1, payload.end());

    switch (result.arType & 0x7FU)
    {
    case 0x01U: // Application rights specified by AID
    case 0x02U: // Application rights specified by DFName
    case 0x03U: // Delegated application management
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
            "Unsupported DUOX access-right type (" + std::to_string(result.arType & 0x7FU) + ").");
    }

    return result;
}

void validateAccessRightsPayload(const CertificateAccessRights &rights)
{
    const std::uint8_t type = rights.arType & 0x7FU;
    const ByteVector &value = rights.arValue;

    const auto validateACMap = [&value](std::size_t offset)
    {
        EXCEPTION_ASSERT_WITH_LOG(offset <= value.size() && value.size() - offset >= 2U,
            LibLogicalAccessException, "Truncated DUOX ACMap.");

        // ACMap is transmitted least-significant byte first.
        // Bits 15-14 are reserved and must be zero.
        EXCEPTION_ASSERT_WITH_LOG((value[offset + 1U] & 0xC0U) == 0U,
            LibLogicalAccessException, "DUOX ACMap has non-zero reserved bits.");
    };

    switch (type)
    {
    case 0x01U: // AID-based application rights
        EXCEPTION_ASSERT_WITH_LOG(value.size() == 5U || value.size() == 10U, LibLogicalAccessException,
            "Invalid DUOX AID access-right payload length (" + std::to_string(value.size()) +
              "), expected 5 or 10.");

        validateACMap(3U);

        if (value.size() == 10U)
            validateACMap(8U);

        break;

    case 0x02U: // DFName-based application rights
    {
        EXCEPTION_ASSERT_WITH_LOG(!value.empty(), LibLogicalAccessException, "Missing DUOX DFName length.");

        const std::size_t nameLength = value[0];
        EXCEPTION_ASSERT_WITH_LOG(nameLength >= 1U && nameLength <= 16U, LibLogicalAccessException,
            "Invalid DUOX DFName length (" + std::to_string(nameLength) + "), expected 1 to 16.");

        // DFName length byte + DFName + ACMap
        EXCEPTION_ASSERT_WITH_LOG(value.size() == 1U + nameLength + 2U, LibLogicalAccessException,
            "Invalid DUOX DFName access-right payload length (" + std::to_string(value.size()) +
              "), expected " + std::to_string(1U + nameLength + 2U) + ".");

        validateACMap(1U + nameLength);
        break;
    }

    case 0x03U: // Delegated application management
    {
        EXCEPTION_ASSERT_WITH_LOG(value.size() >= 3U,
            LibLogicalAccessException, "Truncated DUOX delegated-management payload.");

        const std::size_t uidLength = value[0];
        EXCEPTION_ASSERT_WITH_LOG(uidLength == 0U || uidLength == 7U || uidLength == 10U, LibLogicalAccessException,
            "Invalid DUOX UID length (" + std::to_string(uidLength) + "), expected 0, 7 or 10.");

        const std::size_t operationOffset = 1U + uidLength;
        EXCEPTION_ASSERT_WITH_LOG(value.size() >= operationOffset + 2U,
            LibLogicalAccessException, "Truncated DUOX delegated-management operation.");

        const std::uint8_t operation    = value[operationOffset];
        const std::size_t payloadLength = value[operationOffset + 1U];

        // 0 = application creation, 1 = application deletion
        EXCEPTION_ASSERT_WITH_LOG(operation == 0U || operation == 1U, LibLogicalAccessException,
            "Unsupported DUOX delegated-management operation (" + std::to_string(operation) + ").");

        if (operation == 0U)
        {
            EXCEPTION_ASSERT_WITH_LOG(payloadLength >= 10U && payloadLength <= 33U, LibLogicalAccessException,
                "Invalid DUOX application-creation payload length (" +
                  std::to_string(payloadLength) + "), expected 10 to 33.");
        }
        else
        {
            EXCEPTION_ASSERT_WITH_LOG(payloadLength == 3U, LibLogicalAccessException,
                "Invalid DUOX application-deletion payload length (" + std::to_string(payloadLength) + "), expected 3.");
        }

        EXCEPTION_ASSERT_WITH_LOG(value.size() == operationOffset + 2U + payloadLength,
            LibLogicalAccessException, "DUOX delegated-management payload length mismatch.");

        break;
    }

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
            "Unsupported DUOX access-right type (" + std::to_string(type) + ").");
    }
}

void ensureCertificateInitialized(const X509V3Certificate &certificate)
{
    EXCEPTION_ASSERT_WITH_LOG(certificate.isValid(), std::invalid_argument, "Certificate is not initialized.");
}

void ensureIssuerKeyInitialized(const std::shared_ptr<PublicKey> &issuerKey)
{
    EXCEPTION_ASSERT_WITH_LOG(issuerKey != nullptr, std::invalid_argument, "Issuer public key is null.");

    EXCEPTION_ASSERT_WITH_LOG(issuerKey->getPublicKey() != nullptr,
        std::invalid_argument, "Issuer public key is not initialized.");
}

CurveID curveFromNID(int curveNID)
{
    switch (curveNID)
    {
    case NID_X9_62_prime256v1: return CurveID::NIST_P256;
    case NID_brainpoolP256r1: return CurveID::BRAINPOOL_P256R1;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
            "Unsupported certificate ECC curve (NID " + std::to_string(curveNID) + ").");
    }
}

void validateCertificateValidity(const X509V3Certificate &certificate)
{
    const X509 *x509 = certificate.getX509();

    EXCEPTION_ASSERT_WITH_LOG(x509 != nullptr, LibLogicalAccessException, "Certificate is not initialized.");

    const ASN1_TIME *notBefore = X509_get0_notBefore(x509);
    const ASN1_TIME *notAfter  = X509_get0_notAfter(x509);

    EXCEPTION_ASSERT_WITH_LOG(notBefore != nullptr, LibLogicalAccessException, "Certificate has no notBefore date.");

    EXCEPTION_ASSERT_WITH_LOG(notAfter != nullptr, LibLogicalAccessException, "Certificate has no notAfter date.");

    EXCEPTION_ASSERT_WITH_LOG(ASN1_TIME_check(notBefore) == 1,
        LibLogicalAccessException, "Certificate notBefore date is invalid.");

    EXCEPTION_ASSERT_WITH_LOG(ASN1_TIME_check(notAfter) == 1,
        LibLogicalAccessException, "Certificate notAfter date is invalid.");

    const int beforeResult = X509_cmp_current_time(notBefore);
    const int afterResult  = X509_cmp_current_time(notAfter);

    // A zero result means the comparison failed
    EXCEPTION_ASSERT_WITH_LOG(beforeResult != 0,
        LibLogicalAccessException, "Unable to compare certificate notBefore date with current time.");

    EXCEPTION_ASSERT_WITH_LOG(afterResult != 0,
        LibLogicalAccessException, "Unable to compare certificate notAfter date with current time.");

    EXCEPTION_ASSERT_WITH_LOG(beforeResult < 0, LibLogicalAccessException, "Certificate is not yet valid.");

    EXCEPTION_ASSERT_WITH_LOG(afterResult > 0, LibLogicalAccessException, "Certificate has expired.");
}

void validateIntermediateCA(const X509V3Certificate &certificate)
{
    const X509 *x509 = certificate.getX509();

    EXCEPTION_ASSERT_WITH_LOG(x509 != nullptr, LibLogicalAccessException, "Intermediate certificate is not initialized.");

    BASIC_CONSTRAINTS *rawConstraints = static_cast<BASIC_CONSTRAINTS *>(
        X509_get_ext_d2i(x509, NID_basic_constraints, nullptr, nullptr));

    std::unique_ptr<BASIC_CONSTRAINTS, decltype(&BASIC_CONSTRAINTS_free)> constraints(
        rawConstraints, BASIC_CONSTRAINTS_free);

    EXCEPTION_ASSERT_WITH_LOG(constraints != nullptr, LibLogicalAccessException,
                              "Intermediate certificate has no valid Basic Constraints extension.");

    EXCEPTION_ASSERT_WITH_LOG(constraints->ca != 0, LibLogicalAccessException,
                              "Intermediate certificate is not a CA.");

    ASN1_BIT_STRING *rawUsage = static_cast<ASN1_BIT_STRING *>(X509_get_ext_d2i(x509, NID_key_usage, nullptr, nullptr));

    std::unique_ptr<ASN1_BIT_STRING, decltype(&ASN1_BIT_STRING_free)> usage(rawUsage, ASN1_BIT_STRING_free);

    EXCEPTION_ASSERT_WITH_LOG(usage != nullptr,
        LibLogicalAccessException, "Intermediate certificate has no valid Key Usage extension.");

    // Bit 5 = keyCertSign
    EXCEPTION_ASSERT_WITH_LOG(ASN1_BIT_STRING_get_bit(usage.get(), 5) == 1,
        LibLogicalAccessException, "Intermediate certificate lacks keyCertSign usage.");

    // TODO check later : the supplied chain has exactly one intermediate, so pathLenConstraint must permit zero subordinate
    // CA certificates below it. The leaf does not count as a CA.

    // If pathLenConstraint is present, it must allow the subordinate CA certificates in this chain.
    if (constraints->pathlen != nullptr)
    {
        const long pathLength = ASN1_INTEGER_get(constraints->pathlen);

        // This accepts only a leaf beneath the intermediate; it does not count the leaf as a CA
        EXCEPTION_ASSERT_WITH_LOG(pathLength >= 0,
            LibLogicalAccessException, "Invalid intermediate CA path length constraint.");
    }
}

void validateSerialNumber(const X509V3Certificate &certificate)
{
    const ByteVector serialNumber = certificate.getSerialNumber();

    EXCEPTION_ASSERT_WITH_LOG(!serialNumber.empty(), LibLogicalAccessException, "Certificate serial number is empty.");

    EXCEPTION_ASSERT_WITH_LOG(serialNumber.size() <= SERIAL_NUMBER_MAX_SIZE, LibLogicalAccessException,
        "Certificate serial number is " + std::to_string(serialNumber.size()) +
          " bytes long, DUOX allows at most " + std::to_string(SERIAL_NUMBER_MAX_SIZE) + ".");
}

EVP_PKEY_ptr getCertificatePublicKey(const X509V3Certificate &certificate)
{
    // getEVPPublicKey() throws rather than returning a null key
    EVP_PKEY_ptr publicKey(certificate.getEVPPublicKey(), &EVP_PKEY_free);

    EXCEPTION_ASSERT_WITH_LOG(EVP_PKEY_base_id(publicKey.get()) == EVP_PKEY_EC,
        LibLogicalAccessException, "Certificate public key is not ECC.");

    return publicKey;
}

ByteVector getUncompressedPublicKey(const X509V3Certificate &certificate)
{
    EVP_PKEY_ptr publicKey    = getCertificatePublicKey(certificate);
    std::size_t publicKeySize = 0U;

    EXCEPTION_ASSERT_WITH_LOG(
        EVP_PKEY_get_octet_string_param(publicKey.get(), OSSL_PKEY_PARAM_PUB_KEY, nullptr, 0U, &publicKeySize) == 1,
        LibLogicalAccessException, "Unable to determine EC public key size.");

    ByteVector encodedPublicKey(publicKeySize);

    EXCEPTION_ASSERT_WITH_LOG(EVP_PKEY_get_octet_string_param(publicKey.get(), OSSL_PKEY_PARAM_PUB_KEY,
                                                              encodedPublicKey.data(), encodedPublicKey.size(),
                                                              &publicKeySize) == 1,
        LibLogicalAccessException, "Unable to extract EC public key.");

    encodedPublicKey.resize(publicKeySize);

    EXCEPTION_ASSERT_WITH_LOG(encodedPublicKey.size() == UNCOMPRESSED_P256_POINT_SIZE, LibLogicalAccessException,
        "EC public key is " + std::to_string(encodedPublicKey.size()) + " bytes long, expected " +
          std::to_string(UNCOMPRESSED_P256_POINT_SIZE) + ".");

    // 0x02 / 0x03 would be a compressed point
    EXCEPTION_ASSERT_WITH_LOG(encodedPublicKey.front() == UNCOMPRESSED_POINT_PREFIX, LibLogicalAccessException,
        "EC public key is not an uncompressed point (prefix " +
          std::to_string(encodedPublicKey.front()) + ").");

    return encodedPublicKey;
}

std::shared_ptr<PublicKey> extractPublicKey(const X509V3Certificate &certificate)
{
    EVP_PKEY_ptr publicKey = getCertificatePublicKey(certificate);

    // PublicKey takes ownership of the EVP_PKEY returned by X509_get_pubkey()/X509V3Certificate
    return std::make_shared<PublicKey>(publicKey.release());
}

void validateIssuerName(const X509V3Certificate &certificate, const ByteVector &trustedIssuer)
{
    if (trustedIssuer.empty())
        return;

    const X509 *x509 = certificate.getX509();

    EXCEPTION_ASSERT_WITH_LOG(x509 != nullptr, LibLogicalAccessException, "Certificate is not initialized.");

    const X509_NAME *issuerName = X509_get_issuer_name(x509);

    EXCEPTION_ASSERT_WITH_LOG(issuerName != nullptr, LibLogicalAccessException, "Certificate has no issuer name.");

    // TODO : ManageCARootKey's Issuer bytes are the DER encoding of an X.509 Name;
    //        If the protocol defines Issuer as a different representation, replace this comparison accordingly
    const int encodedLength = i2d_X509_NAME(issuerName, nullptr);

    EXCEPTION_ASSERT_WITH_LOG(encodedLength > 0, LibLogicalAccessException, "Unable to encode certificate issuer name.");

    ByteVector encodedIssuer(static_cast<std::size_t>(encodedLength));
    unsigned char *cursor = encodedIssuer.data();

    EXCEPTION_ASSERT_WITH_LOG(i2d_X509_NAME(issuerName, &cursor) == encodedLength,
        LibLogicalAccessException, "Unable to encode certificate issuer name.");

    EXCEPTION_ASSERT_WITH_LOG(encodedIssuer == trustedIssuer,
        LibLogicalAccessException, "Certificate issuer does not match the configured trusted issuer.");
}

bool certificateNamesMatch(const X509V3Certificate &certificate, const X509V3Certificate &issuer)
{
    const X509 *certificateX509 = certificate.getX509();
    const X509 *issuerX509      = issuer.getX509();

    EXCEPTION_ASSERT_WITH_LOG(certificateX509 != nullptr, LibLogicalAccessException, "Certificate is not initialized.");

    EXCEPTION_ASSERT_WITH_LOG(issuerX509 != nullptr, LibLogicalAccessException, "Issuer certificate is not initialized.");

    const X509_NAME *certificateIssuerName = X509_get_issuer_name(certificateX509);
    const X509_NAME *issuerSubjectName     = X509_get_subject_name(issuerX509);

    EXCEPTION_ASSERT_WITH_LOG(certificateIssuerName != nullptr,
        LibLogicalAccessException, "Certificate has no issuer name.");

    EXCEPTION_ASSERT_WITH_LOG(issuerSubjectName != nullptr,
        LibLogicalAccessException, "Issuer certificate has no subject name.");

    return X509_NAME_cmp(certificateIssuerName, issuerSubjectName) == 0;
}

void validateCertificateIssuerRelationship(const X509V3Certificate &certificate, const X509V3Certificate &issuer)
{
    EXCEPTION_ASSERT_WITH_LOG(certificateNamesMatch(certificate, issuer), LibLogicalAccessException,
        "Leaf certificate issuer does not match intermediate certificate subject.");
}

void validateCertificateCount(const std::vector<ByteVector> &certificates)
{
    EXCEPTION_ASSERT_WITH_LOG(!certificates.empty() && certificates.size() <= 2U, std::invalid_argument,
        "DUOX certificate chain must contain 1 or 2 certificates, got " + std::to_string(certificates.size()) + ".");

    for (const ByteVector &der : certificates)
        EXCEPTION_ASSERT_WITH_LOG(!der.empty(), std::invalid_argument, "Empty certificate in DUOX chain.");
}

} // namespace

void DUOXCertificateValidator::setRevocationCheck(RevocationCheck callback)
{
    g_revocationCheck = callback;
}

ValidatedCertificate DUOXCertificateValidator::parse(const ByteVector &certificateDER)
{
    EXCEPTION_ASSERT_WITH_LOG(!certificateDER.empty(), std::invalid_argument, "Certificate DER data is empty.");

    // Construct the certificate locally and only publish it in the result after every validation step has succeeded
    X509V3Certificate certificate(certificateDER);
    validateStructure(certificate);

    ValidatedCertificate result;
    result.curve = curveFromNID(certificate.getPublicKeyCurveNID());
    result.publicKey = extractPublicKey(certificate);
    // Serial number already validated by validateStructure()
    result.serialNumber = certificate.getSerialNumber();

    const RawAccessRightsExtension extension = extractAccessRightsExtension(certificate);

    result.hasAccessRightsExtension = extension.present;

    if (extension.present)
    {
        result.accessRights = parseAccessRightsPayload(extension.value);
        validateAccessRightsPayload(result.accessRights);
    }

    result.certificate = std::move(certificate);

    return result;
}

CertificateChainValidationResult DUOXCertificateValidator::validateChain(const std::vector<ByteVector> &certificates,
                                        const std::shared_ptr<PublicKey> &caRootKey,
                                        CurveID expectedCurve,
                                        const CertificateAccessRights &caRootAccessRights)
{
    CARootKeyValidationParameters parameters;
    parameters.curve        = expectedCurve;
    parameters.accessRights = caRootAccessRights;

    return validateChain(certificates, caRootKey, parameters);
}

CertificateChainValidationResult DUOXCertificateValidator::validateChain(
    const std::vector<ByteVector> &certificates,
    const std::shared_ptr<PublicKey> &caRootKey,
    const CARootKeyValidationParameters &rootParameters)
{
    validateCertificateCount(certificates);
    ensureIssuerKeyInitialized(caRootKey);

    std::vector<ValidatedCertificate> validatedCertificates;
    validatedCertificates.reserve(certificates.size());

    for (const ByteVector &der : certificates)
    {
        validatedCertificates.emplace_back(parse(der));
        validateForCurve(validatedCertificates.back().certificate, rootParameters.curve);
    }

    // The leaf's issuer must match the trusted issuer configured for the
    // targeted CA root key, when such a name has been configured.
    validateIssuerName(validatedCertificates.front().certificate, rootParameters.trustedIssuer);

    /*
     * The CA root key is always the external trust anchor
     * One certificate :  leaf -> CA root key
     * Two certificates : leaf -> intermediate -> CA root key
     */
    if (validatedCertificates.size() == 1U)
    {
        validateSignature(validatedCertificates.front().certificate, caRootKey);
    }
    else
    {
        ValidatedCertificate &leaf         = validatedCertificates[0];
        ValidatedCertificate &intermediate = validatedCertificates[1];
        validateCertificateIssuerRelationship(leaf.certificate, intermediate.certificate);
        
        // TODO (assumption) the intermediate certificate is expected to be issued directly by the configured CA root public key.
        // The CA root itself is an external trust anchor, not a certificate included in the supplied chain.
        validateStructure(validatedCertificates[1].certificate);

        validateIntermediateCA(intermediate.certificate);

        validateIssuerName(intermediate.certificate, rootParameters.trustedIssuer);
        // Intermediate is directly trusted by the external CA root trust anchor
        validateSignature(intermediate.certificate, caRootKey);
        // Leaf is signed by the intermediate certificate
        validateSignature(leaf.certificate, intermediate.publicKey);

    }

    if (rootParameters.crlEnabled)
    {
        // TODO (missing implementation) connect this callback to the file API
        // Read the configured CRL file from crlFileAid and crlFileNo
        // parse and validate the CRL signature and validity period, and check each certificate serial number
        EXCEPTION_ASSERT_WITH_LOG(g_revocationCheck != nullptr,
            LibLogicalAccessException, "Certificate revocation is enabled but no CRL checker is configured.");

        for (const ValidatedCertificate &certificate : validatedCertificates)
        {
            EXCEPTION_ASSERT_WITH_LOG(
                !g_revocationCheck(rootParameters.crlFileAid, rootParameters.crlFileNo, certificate.serialNumber),
                LibLogicalAccessException, "DUOX certificate has been revoked.");
        }
    }

    CertificateAccessRights effectiveAccessRights = rootParameters.accessRights;
    const ValidatedCertificate &leaf = validatedCertificates.front();
    if (leaf.hasAccessRightsExtension)
        effectiveAccessRights = calculateEffectiveAccessRights(leaf.accessRights, rootParameters.accessRights);

    CertificateChainValidationResult result;
    result.leaf                  = std::move(validatedCertificates.front());
    result.effectiveAccessRights = std::move(effectiveAccessRights);
    result.certificateCount      = certificates.size();

    return result;
}

void DUOXCertificateValidator::validateStructure(const X509V3Certificate &certificate)
{
    ensureCertificateInitialized(certificate);
    validateCertificateValidity(certificate);

    // X.509 version encoding : 0 = v1, 1 = v2, 2 = v3
    const std::int64_t version = certificate.getVersion();
    EXCEPTION_ASSERT_WITH_LOG(version == 2,
        LibLogicalAccessException, "Certificate is X.509 v" + std::to_string(version + 1) + ", DUOX requires v3.");

    validateSerialNumber(certificate);

    // DUOX certificates use ECDSA with SHA-256
    EXCEPTION_ASSERT_WITH_LOG(certificate.getSignatureAlgorithmNID() == NID_ecdsa_with_SHA256,
        LibLogicalAccessException, "Certificate signature algorithm is not ECDSA with SHA-256.");

    // DUOX certificates must contain an ECC public key
    EXCEPTION_ASSERT_WITH_LOG(certificate.getPublicKeyType() == EVP_PKEY_EC,
        LibLogicalAccessException, "Certificate public key is not ECC.");

    // Ensure that the certificate uses one of the ECC curves supported by DUOX
    (void)curveFromNID(certificate.getPublicKeyCurveNID());

    // Ensure that the actual public point uses the DUOX-required uncompressed representation
    // DUOX requires the EC public key to be encoded as : 0x04 || X || Y with 32-byte X and Y coordinates
    (void)getUncompressedPublicKey(certificate);

    // A structurally valid X.509 certificate must contain a signature value
    EXCEPTION_ASSERT_WITH_LOG(!certificate.getSignatureValue().empty(),
        LibLogicalAccessException, "Certificate signature is empty.");
}

void DUOXCertificateValidator::validateForCurve(const X509V3Certificate &certificate, const CurveID expectedCurve)
{
    ensureCertificateInitialized(certificate);

    const int curveNID = certificate.getPublicKeyCurveNID();

    switch (expectedCurve)
    {
    case CurveID::NIST_P256:
        EXCEPTION_ASSERT_WITH_LOG(curveNID == NID_X9_62_prime256v1,
            LibLogicalAccessException, "Certificate does not use the expected NIST P-256 curve.");
        return;

    case CurveID::BRAINPOOL_P256R1:
        EXCEPTION_ASSERT_WITH_LOG(curveNID == NID_brainpoolP256r1,
            LibLogicalAccessException, "Certificate does not use the expected Brainpool P-256r1 curve.");
        return;

    default:
        THROW_EXCEPTION_WITH_LOG(std::invalid_argument,
            "Unsupported expected DUOX curve (" + std::to_string(static_cast<int>(expectedCurve)) + ").");
    }
}

void DUOXCertificateValidator::validateSignature(const X509V3Certificate &certificate,
    const std::shared_ptr<PublicKey> &issuerKey)
{
    ensureCertificateInitialized(certificate);
    ensureIssuerKeyInitialized(issuerKey);

    /*
     * Verifies the certificate signature over the TBSCertificate using the supplied issuer public key
     * It doesn't perform :
     * - chain construction
     * - trust-anchor discovery
     * - certificate-policy validation
     * - access-right evaluation
     * Those responsibilities remain in validateChain()
     */
    EXCEPTION_ASSERT_WITH_LOG(certificate.verify(issuerKey),
        LibLogicalAccessException, "Certificate signature verification failed.");
}

CertificateAccessRights DUOXCertificateValidator::calculateEffectiveAccessRights(
    const CertificateAccessRights &certificateRights,
    const CertificateAccessRights &caRootRights)
{
    const std::uint8_t certificateType = certificateRights.arType & 0x7FU;
    const std::uint8_t rootType        = caRootRights.arType & 0x7FU;

    // Certificate rights may restrict CA-root rights but may never elevate them
    EXCEPTION_ASSERT_WITH_LOG(certificateType == rootType, LibLogicalAccessException,
        "Certificate access-right type (" + std::to_string(certificateType) +
          ") does not match the CA root access-right type (" + std::to_string(rootType) + ").");

    const ByteVector &certificateValue = certificateRights.arValue;
    const ByteVector &rootValue        = caRootRights.arValue;

    EXCEPTION_ASSERT_WITH_LOG(certificateValue.size() == rootValue.size(),
        LibLogicalAccessException, "Certificate and CA root access-right payload lengths differ.");

    // Validate both payloads before calculating effective permissions
    validateAccessRightsPayload(certificateRights);
    validateAccessRightsPayload(caRootRights);

    CertificateAccessRights result;
    result.arType  = caRootRights.arType;
    result.arValue = rootValue;

    const auto intersectACMap = [&certificateValue, &rootValue, &result](std::size_t offset)
    {
        EXCEPTION_ASSERT_WITH_LOG(offset <= certificateValue.size() && certificateValue.size() - offset >= 2U,
            LibLogicalAccessException, "Truncated DUOX ACMap.");

        // ACMap is assumed to be little-endian, as in the existing DUOX payload validator
        const std::uint16_t certificateMap =
            static_cast<std::uint16_t>(certificateValue[offset]) |
            (static_cast<std::uint16_t>(certificateValue[offset + 1U]) << 8U);

        const std::uint16_t rootMap =
            static_cast<std::uint16_t>(rootValue[offset]) |
            (static_cast<std::uint16_t>(rootValue[offset + 1U]) << 8U);

        // A certificate must never grant permissions absent from the CA root's corresponding access map
        const std::uint16_t effectiveMap = certificateMap & rootMap;

        result.arValue[offset] = static_cast<std::uint8_t>(effectiveMap & 0xFFU);
        result.arValue[offset + 1U] = static_cast<std::uint8_t>((effectiveMap >> 8U) & 0xFFU);
    };

    switch (certificateType)
    {
    case 0x01U: // AID-based application rights
        // Payload length (5 or 10) already checked by validateAccessRightsPayload()
        // The identifiers must match before their permissions can be intersected
        EXCEPTION_ASSERT_WITH_LOG(std::equal(certificateValue.begin(), certificateValue.begin() + 3, rootValue.begin()),
            LibLogicalAccessException, "Certificate AID does not match the CA root AID.");

        intersectACMap(3U);

        if (certificateValue.size() == 10U)
        {
            EXCEPTION_ASSERT_WITH_LOG(
                std::equal(certificateValue.begin() + 5, certificateValue.begin() + 8, rootValue.begin() + 5),
                LibLogicalAccessException, "Certificate second AID does not match the CA root second AID.");
            intersectACMap(8U);
        }

        break;

    case 0x02U: // DFName-based application rights
    {
        const std::size_t nameLength = certificateValue[0];

        EXCEPTION_ASSERT_WITH_LOG(certificateValue[0] == rootValue[0], LibLogicalAccessException,
            "Certificate DFName length (" + std::to_string(certificateValue[0]) +
              ") does not match the CA root DFName length (" + std::to_string(rootValue[0]) + ").");

        EXCEPTION_ASSERT_WITH_LOG(
            std::equal(certificateValue.begin() + 1, certificateValue.begin() + 1 + nameLength, rootValue.begin() + 1),
            LibLogicalAccessException, "Certificate DFName does not match the CA root DFName.");

        intersectACMap(1U + nameLength);
        break;
    }

    case 0x03U:
        // TODO delegated application management rights to intersected for delegated application-management operations
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
            "Effective delegated-management rights require the authoritative DUOX policy.");

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
            "Unsupported DUOX access-right type (" + std::to_string(certificateType) + ").");
    }

    return result;
}

} // namespace duox

} // namespace logicalaccess
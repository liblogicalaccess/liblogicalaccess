/**
 * \file sigmai.cpp
 * \brief The SIGMA-I mutual authentication with certificates of the NTAG X DNA.
 *
 * Written from the middleware that NXP publishes for this card (github.com/NXP/nxmw).
 */

#include <logicalaccess/plugins/cards/ntagdna/sigmai.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/crypto/signature_helper.hpp>
#include <logicalaccess/plugins/crypto/x509V3Certificate.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/sha.h>
#include <openssl/x509_vfy.h>

#include <memory>
#include <string>

namespace logicalaccess
{
namespace
{
constexpr unsigned char TAG_KEY_SIZE            = 0x83;
constexpr unsigned char TAG_EPHEMERAL_KEY       = 0x86;
constexpr unsigned char TAG_ENCRYPTED           = 0x87;
constexpr unsigned char TAG_READER_KEY          = 0xA0;
constexpr unsigned char TAG_READER_PROOF        = 0xA1;
constexpr unsigned char TAG_READER_CERT_REQUEST = 0xA2;
constexpr unsigned char TAG_READER_CERT         = 0xA3;
constexpr unsigned char TAG_CARD_PROOF          = 0xB1;
constexpr unsigned char TAG_CARD_CERT_REQUEST   = 0xB2;
constexpr unsigned char TAG_CARD_CERT           = 0xB3;
constexpr unsigned char TAG_SUCCESS             = 0xB4;

// The tag of a certificate is 7F21, or 7F22 if it is compressed.
constexpr unsigned char TAG_CERTIFICATE_PREFIX = 0x7F;
constexpr unsigned char TAG_CERTIFICATE        = 0x21;

constexpr unsigned char KEY_SIZE_AES128     = 0x01;
constexpr unsigned char CERTIFICATE_REQUEST = 0x80; // Then the level is added
constexpr unsigned char CARD_SIGNATURE      = 0x01;
constexpr unsigned char READER_SIGNATURE    = 0x02;

constexpr std::size_t MAX_CERTIFICATES     = 3;
constexpr std::size_t AES_BLOCK_SIZE       = 16;
constexpr std::size_t SESSION_KEY_SIZE     = 16;
constexpr std::size_t NONCE_SIZE           = 13;
constexpr std::size_t TAG_SIZE             = 8;
constexpr std::size_t PUBLIC_KEY_SIZE      = 64;
constexpr std::size_t SIGNATURE_SIZE       = 64;
constexpr unsigned char UNCOMPRESSED_POINT = 0x04;

void append(ByteVector &data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
}

ByteVector encode(unsigned char tag, const ByteVector &value)
{
    ByteVector data = {tag};
    if (value.size() > 0xFF)
        data.insert(data.end(), {0x82, static_cast<unsigned char>(value.size() >> 8)});
    else if (value.size() > 0x7F)
        data.push_back(0x81);
    data.push_back(static_cast<unsigned char>(value.size() & 0xFF));
    append(data, value);
    return data;
}

/// Read the data object at the start, which must have this tag, and remove it.
ByteVector take(ByteVector &data, unsigned char tag)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 2 && data[0] == tag, LibLogicalAccessException,
                              "Unexpected answer in the SIGMA-I authentication.");
    std::size_t position = 2;
    std::size_t length   = data[1];
    if (length > 0x7F)
    {
        const std::size_t size = length & 0x7F;
        EXCEPTION_ASSERT_WITH_LOG(size >= 1 && size <= 2 && data.size() >= position + size,
                                  LibLogicalAccessException, "Invalid length in SIGMA-I data.");
        length = 0;
        for (std::size_t i = 0; i < size; ++i)
            length = length << 8 | data[position++];
    }
    EXCEPTION_ASSERT_WITH_LOG(length <= data.size() - position, LibLogicalAccessException,
                              "Truncated SIGMA-I data.");
    const ByteVector value(data.begin() + position, data.begin() + position + length);
    data.erase(data.begin(), data.begin() + position + length);
    return value;
}

ByteVector takeOnly(ByteVector data, unsigned char tag)
{
    const ByteVector value = take(data, tag);
    EXCEPTION_ASSERT_WITH_LOG(data.empty(), LibLogicalAccessException,
                              "Unexpected data after the SIGMA-I answer.");
    return value;
}

ByteVector sha256(const ByteVector &data)
{
    ByteVector hash(SHA256_DIGEST_LENGTH);
    SHA256(data.data(), data.size(), hash.data());
    return hash;
}

ByteVector derive(const ByteVector &key, const std::string &label, const std::string &context,
                  std::size_t length)
{
    const std::size_t bits = 8 * length;
    ByteVector input       = {0x00, 0x01};
    input.insert(input.end(), label.begin(), label.end());
    input.push_back(0x00);
    input.insert(input.end(), context.begin(), context.end());
    input.push_back(static_cast<unsigned char>(bits >> 8));
    input.push_back(static_cast<unsigned char>(bits & 0xFF));
    input.resize((input.size() + AES_BLOCK_SIZE - 1) / AES_BLOCK_SIZE * AES_BLOCK_SIZE);

    ByteVector derived = openssl::CMACCrypto::cmac(key, "aes", input);
    EXCEPTION_ASSERT_WITH_LOG(derived.size() >= length, LibLogicalAccessException,
                              "Unexpected length of a derived key.");
    derived.resize(length);
    return derived;
}

struct X509StoreDeleter
{
    void operator()(X509_STORE *store) const { X509_STORE_free(store); }
    void operator()(X509_STORE_CTX *context) const { X509_STORE_CTX_free(context); }
    void operator()(STACK_OF(X509) * stack) const { sk_X509_free(stack); }
};

void requireOpenSSL(bool success)
{
    EXCEPTION_ASSERT_WITH_LOG(success, LibLogicalAccessException,
                              "OpenSSL failed in the SIGMA-I authentication.");
}
}

SigmaIHandshake::SigmaIHandshake(const SigmaIParameters &parameters)
    : d_parameters(parameters)
{
    EXCEPTION_ASSERT_WITH_LOG(!parameters.certificates.empty() &&
                                  parameters.certificates.size() <= MAX_CERTIFICATES,
                              LibLogicalAccessException,
                              "The SIGMA-I authentication requires 1 to 3 certificates.");
    EXCEPTION_ASSERT_WITH_LOG(!parameters.trustedCertificates.empty(), LibLogicalAccessException,
                              "The SIGMA-I authentication requires a trusted certificate.");
}

SigmaIHandshake::~SigmaIHandshake()
{
    const security::SecureZeroGuard guard{&d_parameters.privateKey, &d_ephemeral.privateKey,
                                          &d_encryptionKey,         &d_macKey,
                                          &d_sessionKeys.encKey,    &d_sessionKeys.macKey};
}

ByteVector SigmaIHandshake::next(const ByteVector &answer)
{
    const State state = d_state;
    // Any exception below ends the authentication.
    d_state = State::Failed;
    switch (state)
    {
    case State::Start: return start();
    case State::WaitCardProof: return processCardProof(answer);
    case State::WaitCardCertificate: return processCardCertificate(answer);
    case State::WaitResult: return processResult(answer);
    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The SIGMA-I authentication is already over.");
    }
}

const SessionKeys &SigmaIHandshake::getSessionKeys() const
{
    EXCEPTION_ASSERT_WITH_LOG(d_state == State::Done, LibLogicalAccessException,
                              "The SIGMA-I authentication is not done.");
    return d_sessionKeys;
}

const ByteVector &SigmaIHandshake::getCardCertificate() const
{
    EXCEPTION_ASSERT_WITH_LOG(d_state == State::Done, LibLogicalAccessException,
                              "The SIGMA-I authentication is not done.");
    return d_cardCertificates.front();
}

ByteVector SigmaIHandshake::start()
{
    d_ephemeral = generateECKeyPair(d_parameters.curve);
    const ByteVector point = encodeECPoint(d_parameters.curve, d_ephemeral.publicKey);
    d_readerPublicKey.assign(point.begin() + 1, point.end());

    ByteVector message = encode(TAG_KEY_SIZE, {KEY_SIZE_AES128});
    append(message, encode(TAG_EPHEMERAL_KEY, point));
    d_state = State::WaitCardProof;
    return encode(TAG_READER_KEY, message);
}

ByteVector SigmaIHandshake::processCardProof(const ByteVector &answer)
{
    ByteVector message        = takeOnly(answer, TAG_CARD_PROOF);
    const ByteVector keySize  = take(message, TAG_KEY_SIZE);
    const ByteVector encoded  = take(message, TAG_EPHEMERAL_KEY);
    const ByteVector proof    = takeOnly(message, TAG_ENCRYPTED);
    EXCEPTION_ASSERT_WITH_LOG(keySize == ByteVector{KEY_SIZE_AES128}, LibLogicalAccessException,
                              "The card didn't select an AES-128 session.");

    const ECPoint point = decodeECPoint(d_parameters.curve, encoded);
    ByteVector secret =
        deriveECDHSharedSecret(d_parameters.curve, d_ephemeral.privateKey, point);
    const security::SecureZeroGuard guard{&secret};
    deriveKeys(secret, ByteVector(encoded.begin() + 1, encoded.end()));

    d_cardProof = crypt(proof, false);
    EXCEPTION_ASSERT_WITH_LOG(d_cardProof.size() == SHA256_DIGEST_LENGTH + SIGNATURE_SIZE,
                              LibLogicalAccessException, "Invalid proof from the card.");
    return requestCertificate();
}

ByteVector SigmaIHandshake::processCardCertificate(const ByteVector &answer)
{
    ByteVector certificate = crypt(takeOnly(answer, TAG_CARD_CERT), false);
    EXCEPTION_ASSERT_WITH_LOG(certificate.size() > 2 &&
                                  certificate[0] == TAG_CERTIFICATE_PREFIX &&
                                  certificate[1] == TAG_CERTIFICATE,
                              LibLogicalAccessException,
                              "Unsupported format of the certificate of the card.");
    certificate.erase(certificate.begin());
    d_cardCertificates.push_back(takeOnly(certificate, TAG_CERTIFICATE));

    if (d_cardCertificates.size() == 1)
        verifyCardProof();
    if (isCardTrusted())
        return createReaderProof();

    EXCEPTION_ASSERT_WITH_LOG(d_cardCertificates.size() < MAX_CERTIFICATES,
                              LibLogicalAccessException,
                              "The certificate of the card is not signed by a trusted one.");
    return requestCertificate();
}

ByteVector SigmaIHandshake::processResult(const ByteVector &answer)
{
    if (!answer.empty() && answer[0] == TAG_SUCCESS)
    {
        d_state = State::Done;
        return {};
    }

    EXCEPTION_ASSERT_WITH_LOG(d_requestCount < MAX_CERTIFICATES, LibLogicalAccessException,
                              "The card requests too many certificates.");
    ++d_requestCount;
    const ByteVector message = takeOnly(answer, TAG_CARD_CERT_REQUEST);
    const ByteVector request = crypt(takeOnly(message, TAG_ENCRYPTED), false);
    EXCEPTION_ASSERT_WITH_LOG(request.size() == 2 && request[1] == 0x00 &&
                                  request[0] >= CERTIFICATE_REQUEST,
                              LibLogicalAccessException, "Invalid certificate request.");
    const std::size_t level = request[0] - CERTIFICATE_REQUEST;
    EXCEPTION_ASSERT_WITH_LOG(level < d_parameters.certificates.size(),
                              LibLogicalAccessException,
                              "The card requests a parent certificate that isn't set: it doesn't "
                              "trust the ones of the reader.");

    ByteVector certificate = {TAG_CERTIFICATE_PREFIX};
    append(certificate, encode(TAG_CERTIFICATE, d_parameters.certificates[level]));
    d_state = State::WaitResult;
    return encode(TAG_READER_CERT, crypt(certificate, true));
}

ByteVector SigmaIHandshake::requestCertificate()
{
    const auto level = static_cast<unsigned char>(d_cardCertificates.size());
    const ByteVector request =
        crypt({static_cast<unsigned char>(CERTIFICATE_REQUEST + level), 0x00}, true);
    d_state = State::WaitCardCertificate;
    return encode(TAG_READER_CERT_REQUEST, encode(TAG_ENCRYPTED, request));
}

ByteVector SigmaIHandshake::createReaderProof()
{
    ByteVector proof = sha256(d_parameters.certificates.front());
    // Each side signs the key of the other one first.
    const auto signature = signECDSA(
        d_parameters.curve, d_parameters.privateKey,
        createSignedData(READER_SIGNATURE, d_cardPublicKey, d_readerPublicKey, proof));
    append(proof, signature.r);
    append(proof, signature.s);
    const ByteVector message = encode(TAG_ENCRYPTED, crypt(proof, true));
    d_state                  = State::WaitResult;
    return encode(TAG_READER_PROOF, message);
}

void SigmaIHandshake::deriveKeys(const ByteVector &sharedSecret, const ByteVector &cardPublicKey)
{
    EXCEPTION_ASSERT_WITH_LOG(cardPublicKey.size() == PUBLIC_KEY_SIZE, LibLogicalAccessException,
                              "Invalid public key from the card.");
    d_cardPublicKey = cardPublicKey;

    ByteVector transcript = sharedSecret;
    append(transcript, d_readerPublicKey);
    append(transcript, d_cardPublicKey);
    ByteVector key = sha256(transcript);
    const security::SecureZeroGuard guard{&transcript, &key};
    key.resize(SESSION_KEY_SIZE);

    d_encryptionKey      = derive(key, "K_e1", "SIGMA-I", SESSION_KEY_SIZE);
    d_macKey             = derive(key, "K_m1", "SIGMA-I", SESSION_KEY_SIZE);
    d_nonce              = derive(key, "IV_e1", "IVs", NONCE_SIZE);
    d_sessionKeys.encKey = derive(key, "K_e2", "EV2", SESSION_KEY_SIZE);
    d_sessionKeys.macKey = derive(key, "K_m2", "EV2", SESSION_KEY_SIZE);
}

ByteVector SigmaIHandshake::createSignedData(unsigned char prefix, const ByteVector &firstKey,
                                             const ByteVector &secondKey,
                                             const ByteVector &hash) const
{
    ByteVector macInput = {prefix};
    append(macInput, hash);

    // The key sizes that the reader offered, then the one that the card selected
    ByteVector data = {prefix, KEY_SIZE_AES128, KEY_SIZE_AES128};
    append(data, firstKey);
    append(data, secondKey);
    append(data, openssl::CMACCrypto::cmac(d_macKey, "aes", macInput));
    return data;
}

void SigmaIHandshake::verifyCardProof() const
{
    const ByteVector hash(d_cardProof.begin(), d_cardProof.begin() + SHA256_DIGEST_LENGTH);
    const ByteVector signature(d_cardProof.begin() + SHA256_DIGEST_LENGTH, d_cardProof.end());
    EXCEPTION_ASSERT_WITH_LOG(sha256(d_cardCertificates.front()) == hash,
                              LibLogicalAccessException,
                              "The card sent another certificate than the one of its proof.");

    const X509V3Certificate certificate(d_cardCertificates.front());
    // The curve can be another one than for the temporary keys.
    const char *curve      = OBJ_nid2sn(certificate.getPublicKeyCurveNID());
    const auto key         = certificate.getKey();
    std::size_t keySize    = 0;
    ByteVector publicKey(PUBLIC_KEY_SIZE + 1);
    requireOpenSSL(curve && key &&
                   EVP_PKEY_get_octet_string_param(key->getPublicKey(), OSSL_PKEY_PARAM_PUB_KEY,
                                                   publicKey.data(), publicKey.size(),
                                                   &keySize) == 1);
    EXCEPTION_ASSERT_WITH_LOG(keySize == publicKey.size() && publicKey[0] == UNCOMPRESSED_POINT,
                              LibLogicalAccessException,
                              "Unsupported public key in the certificate of the card.");

    const ByteVector data =
        createSignedData(CARD_SIGNATURE, d_readerPublicKey, d_cardPublicKey, hash);
    EXCEPTION_ASSERT_WITH_LOG(
        SignatureHelper::verify_ecdsa(curve, sha256(data), signature, publicKey),
        LibLogicalAccessException, "The signature of the card is wrong.");
}

bool SigmaIHandshake::isCardTrusted() const
{
    // The certificates own what the OpenSSL objects below refer to.
    std::vector<X509V3Certificate> received;
    std::vector<X509V3Certificate> trusted;
    for (const auto &certificate : d_cardCertificates)
        received.emplace_back(certificate);
    for (const auto &certificate : d_parameters.trustedCertificates)
        trusted.emplace_back(certificate);

    const std::unique_ptr<X509_STORE, X509StoreDeleter> store(X509_STORE_new());
    const std::unique_ptr<X509_STORE_CTX, X509StoreDeleter> context(X509_STORE_CTX_new());
    const std::unique_ptr<STACK_OF(X509), X509StoreDeleter> parents(sk_X509_new_null());
    requireOpenSSL(store && context && parents);
    for (auto &certificate : trusted)
        requireOpenSSL(X509_STORE_add_cert(store.get(), certificate.getX509()) == 1);
    for (std::size_t i = 1; i < received.size(); ++i)
        requireOpenSSL(sk_X509_push(parents.get(), received[i].getX509()) > 0);
    requireOpenSSL(X509_STORE_CTX_init(context.get(), store.get(), received.front().getX509(),
                                       parents.get()) == 1);
    // A trusted certificate doesn't have to be a root one.
    X509_STORE_CTX_set_flags(context.get(), X509_V_FLAG_PARTIAL_CHAIN);

    if (X509_verify_cert(context.get()) == 1)
        return true;

    const int error = X509_STORE_CTX_get_error(context.get());
    switch (error)
    {
    case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT:
    case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
    case X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE:
        return false; // One more certificate is needed
    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 std::string("The certificate of the card is refused: ") +
                                     X509_verify_cert_error_string(error));
    }
}

ByteVector SigmaIHandshake::crypt(const ByteVector &data, bool encrypt)
{
    EXCEPTION_ASSERT_WITH_LOG(encrypt || data.size() > TAG_SIZE, LibLogicalAccessException,
                              "Encrypted data too short.");
    const std::size_t size = encrypt ? data.size() : data.size() - TAG_SIZE;
    ByteVector tag(TAG_SIZE);
    if (!encrypt)
        tag.assign(data.begin() + size, data.end());

    const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(
        EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    requireOpenSSL(context != nullptr);
    const int direction = encrypt ? 1 : 0;
    requireOpenSSL(
        EVP_CipherInit_ex(context.get(), EVP_aes_128_ccm(), nullptr, nullptr, nullptr,
                          direction) == 1 &&
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_AEAD_SET_IVLEN,
                            static_cast<int>(NONCE_SIZE), nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_AEAD_SET_TAG, static_cast<int>(TAG_SIZE),
                            encrypt ? nullptr : tag.data()) == 1 &&
        EVP_CipherInit_ex(context.get(), nullptr, nullptr, d_encryptionKey.data(),
                          d_nonce.data(), direction) == 1);

    int length = 0;
    ByteVector result(size);
    requireOpenSSL(EVP_CipherUpdate(context.get(), nullptr, &length, nullptr,
                                    static_cast<int>(size)) == 1);
    // With CCM, the tag is checked here.
    EXCEPTION_ASSERT_WITH_LOG(EVP_CipherUpdate(context.get(), result.data(), &length,
                                               data.data(), static_cast<int>(size)) == 1 &&
                                  length == static_cast<int>(size),
                              LibLogicalAccessException,
                              "The encrypted data of the card is not valid.");
    if (encrypt)
    {
        requireOpenSSL(EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_AEAD_GET_TAG,
                                           static_cast<int>(TAG_SIZE), tag.data()) == 1);
        append(result, tag);
    }

    // The nonce is never used twice.
    for (auto it = d_nonce.rbegin(); it != d_nonce.rend() && ++*it == 0; ++it)
        ;
    return result;
}
}

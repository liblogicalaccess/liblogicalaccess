/**
 * \file basic_duoxecc.cpp
 * \brief Offline tests of the DUOX ECC primitives.
 *
 * Tests :
 *  - EC point encoding / decoding and validation (NIST P-256, BrainpoolP256r1)
 *  - ECDH shared secret computation and input validation
 *  - DUOX session key derivation (binding, determinism, invalid inputs)
 *  - ECDSA sign / verify, DER signature encoding and malformed signatures
 *  - PublicKey construction, assignment and move semantics
 *
 * Keys are generated in memory with OpenSSL : no reader, card or SAM is required.
 */

#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>
#include <logicalaccess/plugins/crypto/public_key.hpp>
#include <logicalaccess/myexception.hpp>

#include <common/test_format.hpp>
#include <common/test_openssl.hpp>
#include <common/test_log.hpp>
#include <common/test_runner.hpp>
#include <common/test_assert.hpp>

#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <openssl/core_names.h>
#include <openssl/bn.h>
#include <openssl/param_build.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace logicalaccess;
using namespace basic_test;

namespace
{

/*
 * ==============================================
 * Test constants
 * ==============================================
 */

constexpr std::size_t DUOX_COORDINATE_SIZE  = 32U;
constexpr std::size_t DUOX_POINT_SIZE       = 65U;
constexpr std::size_t DUOX_SESSION_KEY_SIZE = 16U;

constexpr std::uint8_t UNCOMPRESSED_POINT_PREFIX = 0x04U;

/*
 * ==============================================
 * OpenSSL RAII helpers
 * ==============================================
 */

// opensslFailure, EVPKeyPtr, generateECKey, canGenerateCurve, getUncompressedPublicPoint : common/test_openssl.hpp

using BIGNUM_ptr = std::unique_ptr<BIGNUM, decltype(&BN_free)>;

BIGNUM_ptr makeBIGNUM(BIGNUM *value)
{
    return BIGNUM_ptr(value, &BN_free);
}

/*
 * ==============================================
 * OpenSSL key helpers
 * ==============================================
 */

ByteVector getPrivateScalar(EVP_PKEY *key)
{
    if (key == nullptr)
        throw std::invalid_argument("getPrivateScalar : null key");

    BIGNUM *rawPrivateKey = nullptr;

    if (EVP_PKEY_get_bn_param(key, OSSL_PKEY_PARAM_PRIV_KEY, &rawPrivateKey) != 1)
        opensslFailure("EVP_PKEY_get_bn_param(priv-key)");

    BIGNUM_ptr privateKey = makeBIGNUM(rawPrivateKey);
    ByteVector result(DUOX_COORDINATE_SIZE);

    if (BN_bn2binpad(privateKey.get(), result.data(), static_cast<int>(result.size())) != static_cast<int>(result.size()))
        opensslFailure("BN_bn2binpad(private-key)");

    return result;
}

ECPoint getDUOXPoint(EVP_PKEY *key, CurveID curve)
{
    return decodeECPoint(curve, getUncompressedPublicPoint(key));
}

PublicKey makePublicKey(EVP_PKEY *key)
{
    if (key == nullptr)
        throw std::invalid_argument("makePublicKey : null key");

    EVP_PKEY *duplicate = EVP_PKEY_dup(key);

    if (duplicate == nullptr)
        opensslFailure("EVP_PKEY_dup");

    return PublicKey(duplicate);
}

/*
 * ==============================================
 * Curve tests
 * ==============================================
 */

void testCoordinateSize()
{
    log::section("DUOX ECC : coordinate sizes.");

    require(getCoordinateSize(CurveID::NIST_P256) == DUOX_COORDINATE_SIZE,
           "NIST P-256 coordinate size must be 32.");
    require(getCoordinateSize(CurveID::BRAINPOOL_P256R1) == DUOX_COORDINATE_SIZE,
           "Brainpool P-256r1 coordinate size must be 32.");

    log::pass("Both DUOX curves use 32-byte coordinates.");
}

void testUnsupportedCurve()
{
    log::section("DUOX ECC : unsupported curve.");

    const auto unsupported = static_cast<CurveID>(0xFF);
    expectThrows<LibLogicalAccessException>([&unsupported] { getCoordinateSize(unsupported); }, "Unsupported curve identifier.");

    log::pass("Unsupported curve correctly rejected.");
}

/*
 * ==============================================
 * EC point encoding / decoding
 * ==============================================
 */

void testP256PointEncodeDecode()
{
    log::section("DUOX ECC : P-256 point encode/decode.");

    const EVPKeyPtr key    = generateECKey(NID_X9_62_prime256v1);

    const ByteVector original = getUncompressedPublicPoint(key.get());
    require(original.size() == DUOX_POINT_SIZE, "P-256 uncompressed point must contain 65 bytes.");
    require(original[0] == UNCOMPRESSED_POINT_PREFIX, "P-256 point must use uncompressed encoding.");

    const ECPoint point = decodeECPoint(CurveID::NIST_P256, original);
    require(point.x.size() == DUOX_COORDINATE_SIZE, "P-256 X coordinate must contain 32 bytes.");
    require(point.y.size() == DUOX_COORDINATE_SIZE, "P-256 Y coordinate must contain 32 bytes.");

    const ByteVector encoded = encodeECPoint(CurveID::NIST_P256, point);
    require(encoded == original, "P-256 encode/decode round-trip must preserve bytes.");
    require(validateECPoint(CurveID::NIST_P256, point), "generated P-256 point must validate.");

    log::pass("P-256 point round-trip succeeded.");
}

void testBrainpoolPointEncodeDecode()
{
    log::section("DUOX ECC : Brainpool point encode/decode.");

    if (!canGenerateCurve(NID_brainpoolP256r1))
        throw TestSkipped("OpenSSL runtime cannot generate Brainpool P-256r1");

    const EVPKeyPtr key = generateECKey(NID_brainpoolP256r1);

    const ByteVector original = getUncompressedPublicPoint(key.get());
    require(original.size() == DUOX_POINT_SIZE, "Brainpool P-256r1 point must contain 65 bytes.");
    require(original[0] == UNCOMPRESSED_POINT_PREFIX, "Brainpool point must use uncompressed encoding.");

    const ECPoint point = decodeECPoint(CurveID::BRAINPOOL_P256R1, original);
    require(point.x.size() == DUOX_COORDINATE_SIZE, "Brainpool X coordinate must contain 32 bytes.");
    require(point.y.size() == DUOX_COORDINATE_SIZE, "Brainpool Y coordinate must contain 32 bytes.");

    const ByteVector encoded = encodeECPoint(CurveID::BRAINPOOL_P256R1, point);
    require(encoded == original, "Brainpool encode/decode round-trip must preserve bytes");
    require(validateECPoint(CurveID::BRAINPOOL_P256R1, point), "generated Brainpool point must validate");

    log::pass("Brainpool P-256r1 point round-trip succeeded.");
}

void testMalformedPointEncoding()
{
    log::section("DUOX ECC : malformed point encoding.");

    const CurveID curve = CurveID::NIST_P256;

    expectThrows<LibLogicalAccessException>([&curve] { decodeECPoint(curve, ByteVector{}); },
        "empty EC point.");
    expectThrows<LibLogicalAccessException>([&curve] { decodeECPoint(curve, ByteVector{0x04}); },
        "point containing only prefix.");
    expectThrows<LibLogicalAccessException>([&curve] { decodeECPoint(curve, ByteVector(64, 0x00)); },
        "64-byte point without prefix.");
    expectThrows<LibLogicalAccessException>([&curve] { decodeECPoint(curve, ByteVector(66, 0x00)); },
        "incorrect point length.");

    ByteVector wrongPrefix(DUOX_POINT_SIZE, 0x00);
    wrongPrefix[0] = 0x02;
    expectThrows<LibLogicalAccessException>([&curve, &wrongPrefix] { decodeECPoint(curve, wrongPrefix); }, "compressed point encoding.");

    wrongPrefix[0] = 0x06;
    expectThrows<LibLogicalAccessException>([&curve, &wrongPrefix] { decodeECPoint(curve, wrongPrefix); }, "hybrid/unknown point encoding.");

    log::pass("Malformed point encodings correctly rejected.");
}

void testPointWrongCurve()
{
    log::section("DUOX ECC : point wrong-curve rejection.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    const ECPoint point = getDUOXPoint(key.get(), CurveID::NIST_P256);
    require(validateECPoint(CurveID::NIST_P256, point), "P-256 point must validate on P-256.");
    require(!validateECPoint(CurveID::BRAINPOOL_P256R1, point), "P-256 point must not validate on Brainpool.");

    log::pass("Wrong-curve point correctly rejected.");
}

void testPointInvalidCoordinates()
{
    log::section("DUOX ECC : invalid point coordinates.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    const ECPoint valid = getDUOXPoint(key.get(), CurveID::NIST_P256);
    require(validateECPoint(CurveID::NIST_P256, valid), "generated point must validate.");

    ECPoint invalid = valid;
    invalid.x[0] ^= 0x01;
    require(!validateECPoint(CurveID::NIST_P256, invalid), "modified point must fail validation.");

    log::pass("Invalid point coordinates correctly rejected.");
}

void testPointInvalidSizes()
{
    log::section("DUOX ECC : invalid coordinate sizes.");

    ECPoint point;
    point.x = ByteVector(31, 0x00);
    point.y = ByteVector(32, 0x00);
    expectThrows<LibLogicalAccessException>([&point] { encodeECPoint(CurveID::NIST_P256, point); },
        "31-byte X coordinate.");

    point.x = ByteVector(32, 0x00);
    point.y = ByteVector(31, 0x00);
    expectThrows<LibLogicalAccessException>([&point] { encodeECPoint(CurveID::NIST_P256, point); },
        "31-byte Y coordinate.");

    point.x = ByteVector(33, 0x00);
    point.y = ByteVector(32, 0x00);
    expectThrows<LibLogicalAccessException>([&point] { encodeECPoint(CurveID::NIST_P256, point); },
        "33-byte X coordinate.");

    log::pass("Invalid coordinate sizes correctly rejected.");
}

/*
 * ==============================================
 * ECDH
 * ==============================================
 */

void testP256ECDH()
{
    log::section("DUOX ECC : P-256 ECDH.");

    const EVPKeyPtr keyA = generateECKey(NID_X9_62_prime256v1);
    const EVPKeyPtr keyB = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKeyA = getPrivateScalar(keyA.get());
    const ByteVector privateKeyB = getPrivateScalar(keyB.get());

    const ECPoint publicKeyA = getDUOXPoint(keyA.get(), CurveID::NIST_P256);
    const ECPoint publicKeyB = getDUOXPoint(keyB.get(), CurveID::NIST_P256);

    const ByteVector sharedSecretA = deriveECDHSharedSecret(CurveID::NIST_P256, privateKeyA, publicKeyB);
    const ByteVector sharedSecretB = deriveECDHSharedSecret(CurveID::NIST_P256, privateKeyB, publicKeyA);

    require(sharedSecretA.size() == DUOX_COORDINATE_SIZE, "P-256 ECDH secret must be 32 bytes.");
    require(sharedSecretB.size() == DUOX_COORDINATE_SIZE, "P-256 ECDH secret must be 32 bytes.");
    require(sharedSecretA  == sharedSecretB, "both sides of P-256 ECDH must derive the same secret.");
    require(!sharedSecretA.empty(), "ECDH secret must not be empty");

    log::field("Shared secret size", sharedSecretA.size());
    log::field("Shared secret", toHex(sharedSecretA));

    log::pass("P-256 ECDH succeeded.");
}

void testBrainpoolECDH()
{
    log::section("DUOX ECC : Brainpool P-256r1 ECDH.");

    if (!canGenerateCurve(NID_brainpoolP256r1))
        throw TestSkipped("OpenSSL runtime cannot generate Brainpool P-256r1");

    const EVPKeyPtr keyA = generateECKey(NID_brainpoolP256r1);
    const EVPKeyPtr keyB = generateECKey(NID_brainpoolP256r1);

    const ByteVector privateKeyA = getPrivateScalar(keyA.get());
    const ByteVector privateKeyB = getPrivateScalar(keyB.get());

    const ECPoint publicKeyA = getDUOXPoint(keyA.get(), CurveID::BRAINPOOL_P256R1);
    const ECPoint publicKeyB = getDUOXPoint(keyB.get(), CurveID::BRAINPOOL_P256R1);

    const ByteVector sharedSecretA = deriveECDHSharedSecret(CurveID::BRAINPOOL_P256R1, privateKeyA, publicKeyB);
    const ByteVector sharedSecretB = deriveECDHSharedSecret(CurveID::BRAINPOOL_P256R1, privateKeyB, publicKeyA);

    require(sharedSecretA.size() == DUOX_COORDINATE_SIZE, "Brainpool ECDH secret must be 32 bytes.");
    require(sharedSecretB.size() == DUOX_COORDINATE_SIZE, "Brainpool ECDH secret must be 32 bytes.");
    require(sharedSecretA == sharedSecretB, "both sides of Brainpool ECDH must derive the same secret.");

    log::pass("Brainpool P-256r1 ECDH succeeded.");
}

void testECDHInvalidPrivateKey()
{
    log::section("DUOX ECC : invalid ECDH private keys.");

    const EVPKeyPtr peer = generateECKey(NID_X9_62_prime256v1);
    const ECPoint peerPublic = getDUOXPoint(peer.get(), CurveID::NIST_P256);

    expectThrows<LibLogicalAccessException>(
        [&peerPublic] { deriveECDHSharedSecret(CurveID::NIST_P256, ByteVector{}, peerPublic); }, "empty ECDH private key.");
    expectThrows<LibLogicalAccessException>(
        [&peerPublic] { deriveECDHSharedSecret(CurveID::NIST_P256, ByteVector(31, 0x01), peerPublic); }, "31-byte ECDH private key.");
    expectThrows<LibLogicalAccessException>(
        [&peerPublic] { deriveECDHSharedSecret(CurveID::NIST_P256, ByteVector(33, 0x01), peerPublic); }, "33-byte ECDH private key.");
    expectThrows<LibLogicalAccessException>(
        [&peerPublic] { deriveECDHSharedSecret(CurveID::NIST_P256, ByteVector(32, 0x00), peerPublic); }, "zero ECDH private key.");

    log::pass("Invalid ECDH private keys correctly rejected.");
}

void testECDHInvalidPeerPoint()
{
    log::section("DUOX ECC : invalid ECDH peer point.");

    const EVPKeyPtr keyA = generateECKey(NID_X9_62_prime256v1);
    const ByteVector privateKeyA = getPrivateScalar(keyA.get());

    ECPoint invalidPoint;

    invalidPoint.x = ByteVector(DUOX_COORDINATE_SIZE, 0x00);
    invalidPoint.y = ByteVector(DUOX_COORDINATE_SIZE, 0x00);
    expectThrows<LibLogicalAccessException>(
        [&invalidPoint, &privateKeyA] { deriveECDHSharedSecret(CurveID::NIST_P256, privateKeyA, invalidPoint); }, "invalid ECDH peer point.");

    log::pass("Invalid ECDH peer point correctly rejected.");
}

void testECDHWrongCurve()
{
    log::section("DUOX ECC : ECDH wrong-curve rejection.");

    const EVPKeyPtr keyA = generateECKey(NID_X9_62_prime256v1);
    const EVPKeyPtr keyB = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKeyA = getPrivateScalar(keyA.get());
    const ECPoint publicKeyB = getDUOXPoint(keyB.get(), CurveID::NIST_P256);

    expectThrows<LibLogicalAccessException>(
        [&privateKeyA, &publicKeyB] { deriveECDHSharedSecret(CurveID::BRAINPOOL_P256R1, privateKeyA, publicKeyB); },
        "P-256 key used with Brainpool ECDH");

    log::pass("Wrong-curve ECDH correctly rejected.");
}

/*
 * ==============================================
 * DUOX ECC session key derivation
 * ==============================================
 */

void testDUOXSessionKeyDerivation()
{
    log::section("DUOX ECC : session key derivation.");

    const EVPKeyPtr keyA = generateECKey(NID_X9_62_prime256v1);
    const EVPKeyPtr keyB = generateECKey(NID_X9_62_prime256v1);

    const ECPoint publicA = getDUOXPoint(keyA.get(), CurveID::NIST_P256);
    const ECPoint publicB = getDUOXPoint(keyB.get(), CurveID::NIST_P256);

    const ByteVector privateA = getPrivateScalar(keyA.get());

    const ByteVector sharedSecret = deriveECDHSharedSecret(CurveID::NIST_P256, privateA, publicB);

    const SessionKeys keys = deriveSessionKeys(publicA, publicB, sharedSecret);

    require(keys.encKey.size() == DUOX_SESSION_KEY_SIZE, "DUOX ENC session key must be 16 bytes");
    require(keys.macKey.size() == DUOX_SESSION_KEY_SIZE, "DUOX MAC session key must be 16 bytes");
    require(keys.encKey != keys.macKey, "DUOX ENC and MAC session keys must differ");

    log::pass("DUOX session-key derivation succeeded.");
}

void testDUOXSessionKeyBinding()
{
    log::section("DUOX ECC : session key binding.");

    const EVPKeyPtr keyA = generateECKey(NID_X9_62_prime256v1);
    const EVPKeyPtr keyB = generateECKey(NID_X9_62_prime256v1);

    const ECPoint publicA = getDUOXPoint(keyA.get(), CurveID::NIST_P256);
    const ECPoint publicB = getDUOXPoint(keyB.get(), CurveID::NIST_P256);

    const ByteVector privateA = getPrivateScalar(keyA.get());

    const ByteVector sharedSecret = deriveECDHSharedSecret(CurveID::NIST_P256, privateA, publicB);

    const SessionKeys keys1 = deriveSessionKeys(publicA, publicB, sharedSecret);

    ECPoint modifiedPublicB = publicB;
    modifiedPublicB.x.back() ^= 0x01;

    const SessionKeys keys2 = deriveSessionKeys(publicA, modifiedPublicB, sharedSecret);

    require(keys1.encKey != keys2.encKey, "Changing ephemeral public key must change ENC session key");
    require(keys1.macKey != keys2.macKey, "Changing ephemeral public key must change MAC session key");

    log::pass("DUOX session keys correctly depend on ephemeral public keys.");
}

void testDUOXSessionKeyDerivationInvalidInputs()
{
    log::section("DUOX ECC : invalid session key derivation inputs.");

    const ECPoint publicA{ByteVector(32, 0x11), ByteVector(32, 0x22)};
    const ECPoint publicB{ByteVector(32, 0x33), ByteVector(32, 0x44)};

    const ByteVector sharedSecret(DUOX_COORDINATE_SIZE, 0x55);

    expectThrows<LibLogicalAccessException>(
        [&publicB, &sharedSecret] { deriveSessionKeys(ECPoint{}, publicB, sharedSecret); }, "invalid ephemeral public key A.");
    expectThrows<LibLogicalAccessException>(
        [&publicA, &sharedSecret] { deriveSessionKeys(publicA, ECPoint{}, sharedSecret); }, "invalid ephemeral public key B.");
    expectThrows<LibLogicalAccessException>(
        [&publicA, &publicB] { deriveSessionKeys(publicA, publicB, ByteVector(31, 0x55)); }, "31-byte shared secret.");
    expectThrows<LibLogicalAccessException>(
        [&publicA, &publicB] { deriveSessionKeys(publicA, publicB, ByteVector(33, 0x55)); }, "33-byte shared secret.");

    log::pass("Invalid session-key derivation inputs correctly rejected.");
}

void testDUOXSessionKeyDerivationDeterministic()
{
    log::section("DUOX ECC : session key derivation determinism.");

    // These are intentionally arbitrary fixed byte strings : this test verifies KDF determinism, not EC point validity
    const ECPoint publicA{ByteVector(32, 0x11), ByteVector(32, 0x22)};
    const ECPoint publicB{ByteVector(32, 0x33), ByteVector(32, 0x44)};

    const ByteVector sharedSecret(DUOX_COORDINATE_SIZE, 0x55);

    const SessionKeys keys1 = deriveSessionKeys(publicA, publicB, sharedSecret);
    const SessionKeys keys2 = deriveSessionKeys(publicA, publicB, sharedSecret);

    require(keys1.encKey == keys2.encKey, "KDF must be deterministic for identical inputs.");
    require(keys1.macKey == keys2.macKey, "KDF must be deterministic for identical inputs.");

    log::pass("DUOX session-key derivation is deterministic.");
}

void testBrainpoolSessionKeyDerivation()
{
    log::section("DUOX ECC : Brainpool session key derivation.");

    if (!canGenerateCurve(NID_brainpoolP256r1))
        throw TestSkipped("OpenSSL runtime cannot generate Brainpool P-256r1");

    const EVPKeyPtr keyA = generateECKey(NID_brainpoolP256r1);
    const EVPKeyPtr keyB = generateECKey(NID_brainpoolP256r1);

    const ECPoint publicA = getDUOXPoint(keyA.get(), CurveID::BRAINPOOL_P256R1);
    const ECPoint publicB = getDUOXPoint(keyB.get(), CurveID::BRAINPOOL_P256R1);

    const ByteVector privateA = getPrivateScalar(keyA.get());

    const ByteVector sharedSecret = deriveECDHSharedSecret(CurveID::BRAINPOOL_P256R1, privateA, publicB);

    const SessionKeys keys = deriveSessionKeys(publicA, publicB, sharedSecret);

    require(keys.encKey.size() == DUOX_SESSION_KEY_SIZE, "Brainpool DUOX ENC session key must be 16 bytes.");
    require(keys.macKey.size() == DUOX_SESSION_KEY_SIZE, "Brainpool DUOX MAC session key must be 16 bytes.");
    require(keys.encKey != keys.macKey, "Brainpool DUOX ENC and MAC session keys must differ.");

    log::pass("Brainpool session-key derivation succeeded.");
}

/*
 * ==============================================
 * ECDSA
 * ==============================================
 */

void testP256ECDSASignVerify()
{
    log::section("DUOX ECC : P-256 ECDSA sign/verify.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKey = getPrivateScalar(key.get());
    PublicKey publicKey = makePublicKey(key.get());

    const ByteVector message{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
    const ECDSASignature signature = signECDSA(CurveID::NIST_P256, privateKey, message);

    require(signature.r.size() == DUOX_COORDINATE_SIZE, "ECDSA r must be exactly 32 bytes.");
    require(signature.s.size() == DUOX_COORDINATE_SIZE, "ECDSA s must be exactly 32 bytes.");
    require(verifyECDSA(CurveID::NIST_P256, publicKey, message, signature), "generated P-256 ECDSA signature must verify.");

    log::field("r", toHex(signature.r));
    log::field("s", toHex(signature.s));

    log::pass("P-256 ECDSA sign/verify succeeded.");
}

void testBrainpoolECDSASignVerify()
{
    log::section("DUOX ECC : Brainpool P-256r1 ECDSA sign/verify.");

    if (!canGenerateCurve(NID_brainpoolP256r1))
        throw TestSkipped("OpenSSL runtime cannot generate Brainpool P-256r1");

    const EVPKeyPtr key = generateECKey(NID_brainpoolP256r1);

    const ByteVector privateKey = getPrivateScalar(key.get());
    PublicKey publicKey = makePublicKey(key.get());

    const ByteVector message{0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80};
    const ECDSASignature signature = signECDSA(CurveID::BRAINPOOL_P256R1, privateKey, message);

    require(signature.r.size() == DUOX_COORDINATE_SIZE,
           "Brainpool ECDSA r must be exactly 32 bytes");
    require(signature.s.size() == DUOX_COORDINATE_SIZE,
           "Brainpool ECDSA s must be exactly 32 bytes");
    require(verifyECDSA(CurveID::BRAINPOOL_P256R1, publicKey, message, signature),
           "generated Brainpool ECDSA signature must verify");

    log::pass("Brainpool P-256r1 ECDSA sign/verify succeeded.");
}

void testECDSAWrongMessage()
{
    log::section("DUOX ECC : ECDSA wrong message rejection.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKey = getPrivateScalar(key.get());
    PublicKey publicKey = makePublicKey(key.get());

    const ByteVector message{0x01, 0x02, 0x03};
    const ECDSASignature signature = signECDSA(CurveID::NIST_P256, privateKey, message);

    ByteVector modifiedMessage = message;
    modifiedMessage[0] ^= 0x01;

    require(!verifyECDSA(CurveID::NIST_P256, publicKey, modifiedMessage, signature),
           "ECDSA signature must fail for modified message.");

    log::pass("Modified message correctly rejected.");
}

void testECDSAWrongSignature()
{
    log::section("DUOX ECC : modified ECDSA signature rejection.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKey = getPrivateScalar(key.get());
    PublicKey publicKey = makePublicKey(key.get());

    const ByteVector message{0x01, 0x02, 0x03};
    const ECDSASignature signature = signECDSA(CurveID::NIST_P256, privateKey, message);

    ByteVector modifiedMessage = message;
    modifiedMessage[0] ^= 0x01;

    require(!verifyECDSA(CurveID::NIST_P256, publicKey, modifiedMessage, signature),
           "ECDSA signature must fail for modified message.");

    log::pass("Modified ECDSA signatures correctly rejected.");
}

void testECDSAWrongPublicKey()
{
    log::section("DUOX ECC : wrong ECDSA public key rejection.");

    const EVPKeyPtr signer = generateECKey(NID_X9_62_prime256v1);
    const EVPKeyPtr wrong = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKey = getPrivateScalar(signer.get());
    PublicKey wrongPublicKey = makePublicKey(wrong.get());

    const ByteVector message{0xAA, 0xBB, 0xCC};
    const ECDSASignature signature = signECDSA(CurveID::NIST_P256, privateKey, message);

    require(!verifyECDSA(CurveID::NIST_P256, wrongPublicKey, message, signature),
           "signature must not verify with unrelated public key.");

    log::pass("Unrelated ECDSA public key correctly rejected.");
}

void testECDSAInvalidInputs()
{
    log::section("DUOX ECC : invalid ECDSA inputs.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    PublicKey publicKey = makePublicKey(key.get());

    const ByteVector message{0x01, 0x02};

    expectThrows<LibLogicalAccessException>(
        [&message] { signECDSA(CurveID::NIST_P256, ByteVector{}, message); }, "empty ECDSA private key.");
    expectThrows<LibLogicalAccessException>(
        [&message] { signECDSA(CurveID::NIST_P256, ByteVector(31, 0x01), message); }, "31-byte ECDSA private key.");
    expectThrows<LibLogicalAccessException>(
        [&message] { signECDSA(CurveID::NIST_P256, ByteVector(33, 0x01), message); }, "33-byte ECDSA private key.");
    expectThrows<LibLogicalAccessException>(
        [&message] { signECDSA(CurveID::NIST_P256, ByteVector(32, 0x00), message); }, "zero ECDSA private key.");

    ECDSASignature invalidSignature;
    invalidSignature.r = ByteVector(31, 0x01);
    invalidSignature.s = ByteVector(32, 0x01);

    expectThrows<LibLogicalAccessException>(
        [&invalidSignature, &message, &publicKey] { verifyECDSA(CurveID::NIST_P256, publicKey, message, invalidSignature); }, "31-byte ECDSA r.");

    invalidSignature.r = ByteVector(32, 0x01);
    invalidSignature.s = ByteVector(31, 0x01);

    expectThrows<LibLogicalAccessException>(
        [&invalidSignature, &message, &publicKey] { verifyECDSA(CurveID::NIST_P256, publicKey, message, invalidSignature); }, "31-byte ECDSA s.");

    log::pass("Invalid ECDSA inputs correctly rejected.");
}

/*
 * ==============================================
 * DER ECDSA signature encoding
 * ==============================================
 */

void testECDSADERRoundTrip()
{
    log::section("DUOX ECC : ECDSA DER round-trip.");

    const EVPKeyPtr key = generateECKey(NID_X9_62_prime256v1);

    const ByteVector privateKey = getPrivateScalar(key.get());

    const ByteVector message{0xDE, 0xAD, 0xBE, 0xEF};

    const ECDSASignature original = signECDSA(CurveID::NIST_P256, privateKey, message);
    const ByteVector der = encodeECDSASignatureDER(original);

    require(!der.empty(), "DER signature must not be empty.");

    const ECDSASignature decoded = decodeECDSASignatureDER(der);

    require(decoded.r.size() == DUOX_COORDINATE_SIZE, "decoded DER r must be 32 bytes.");
    require(decoded.s.size() == DUOX_COORDINATE_SIZE, "decoded DER s must be 32 bytes.");
    require(decoded.r == original.r, "DER round-trip must preserve r.");
    require(decoded.s == original.s, "DER round-trip must preserve s.");

    log::pass("ECDSA DER round-trip succeeded.");
}

void testECDSADERMalformed()
{
    log::section("DUOX ECC : malformed ECDSA DER.");

    expectThrows<LibLogicalAccessException>(
        [] { decodeECDSASignatureDER(ByteVector{}); }, "empty DER signature.");
    expectThrows<LibLogicalAccessException>(
        [] { decodeECDSASignatureDER(ByteVector{0x01, 0x02, 0x03}); }, "non-SEQUENCE DER signature.");
    expectThrows<LibLogicalAccessException>(
        [] { decodeECDSASignatureDER(ByteVector{0x30, 0x00}); }, "empty DER SEQUENCE.");

    // SEQUENCE containing only one INTEGER.
    expectThrows<LibLogicalAccessException>(
        [] { decodeECDSASignatureDER(ByteVector{0x30, 0x03, 0x02, 0x01, 0x01}); }, "DER signature missing s.");

    //SEQUENCE containing an INTEGER with zero length.
    expectThrows<LibLogicalAccessException>(
        [] { decodeECDSASignatureDER(ByteVector{0x30, 0x05, 0x02, 0x00, 0x02, 0x01, 0x01}); },
        "DER signature with zero-length r.");

    log::pass("Malformed ECDSA DER correctly rejected.");
}

void testECDSADERSignatureSizes()
{
    log::section("DUOX ECC : ECDSA DER signature size validation.");

    ECDSASignature signature;

    signature.r = ByteVector(31, 0x01);
    signature.s = ByteVector(32, 0x01);
    expectThrows<LibLogicalAccessException>([&signature] { encodeECDSASignatureDER(signature); }, "31-byte r.");

    signature.r = ByteVector(32, 0x01);
    signature.s = ByteVector(31, 0x01);
    expectThrows<LibLogicalAccessException>([&signature] { encodeECDSASignatureDER(signature); }, "31-byte s.");

    signature.r = ByteVector(33, 0x01);
    signature.s = ByteVector(32, 0x01);
    expectThrows<LibLogicalAccessException>([&signature] { encodeECDSASignatureDER(signature); }, "33-byte r.");

    log::pass("Invalid DER signature component sizes correctly rejected.");
}

/*
 * ==============================================
 * PublicKey ownership / move semantics
 * ==============================================
 */

void testPublicKeyDefault()
{
    log::section("PublicKey : default construction.");

    PublicKey key;
    require(key.getPublicKey() == nullptr, "default PublicKey must not contain an EVP_PKEY.");

    log::pass("Default PublicKey is empty.");
}

void testPublicKeyConstruction()
{
    log::section("PublicKey : ownership construction.");

    EVPKeyPtr generated = generateECKey(NID_X9_62_prime256v1);
    EVP_PKEY *raw = generated.release();

    PublicKey key(raw);

    require(key.getPublicKey() == raw, "PublicKey must take ownership of supplied EVP_PKEY.");
    require(key.getPublicKey() != nullptr, "PublicKey must contain supplied EVP_PKEY.");

    log::pass("PublicKey ownership construction succeeded.");
}

void testPublicKeySet()
{
    log::section("PublicKey : setPublicKey.");

    EVPKeyPtr first = generateECKey(NID_X9_62_prime256v1);
    EVPKeyPtr second = generateECKey(NID_X9_62_prime256v1);

    PublicKey key(first.release());
    EVP_PKEY *secondRaw = second.release();
    key.setPublicKey(secondRaw);

    require(key.getPublicKey() == secondRaw, "setPublicKey must replace the owned EVP_PKEY");

    log::pass("PublicKey replacement succeeded.");
}

void testPublicKeyMoveConstruction()
{
    log::section("PublicKey : move construction.");

    EVPKeyPtr generated = generateECKey(NID_X9_62_prime256v1);

    PublicKey original(generated.release());

    EVP_PKEY *originalKey = original.getPublicKey();
    require(originalKey != nullptr, "original PublicKey must contain key.");

    PublicKey moved(std::move(original));
    require(moved.getPublicKey() == originalKey, "move construction must transfer EVP_PKEY.");
    require(original.getPublicKey() == nullptr, "moved-from PublicKey must be empty.");

    log::pass("PublicKey move construction succeeded.");
}

void testPublicKeyMoveAssignment()
{
    log::section("PublicKey : move assignment.");

    EVPKeyPtr first = generateECKey(NID_X9_62_prime256v1);
    EVPKeyPtr second = generateECKey(NID_X9_62_prime256v1);

    PublicKey source(first.release());
    PublicKey destination(second.release());

    EVP_PKEY *sourceKey = source.getPublicKey();
    require(sourceKey != nullptr, "source must contain key before move");

    destination = std::move(source);
    require(destination.getPublicKey() == sourceKey, "move assignment must transfer source key.");
    require(source.getPublicKey() == nullptr, "moved-from PublicKey must be empty.");

    log::pass("PublicKey move assignment succeeded.");
}

} // namespace

int main()
{
    log::banner("LLA DUOX ECC TEST SUITE");
    log::field("OpenSSL", OpenSSL_version(OPENSSL_VERSION));

    TestSuite suite("LLA DUOX ECC");

#define ADD_TEST(function) suite.add(#function, function)

    // Curve abstraction
    ADD_TEST(testCoordinateSize);
    ADD_TEST(testUnsupportedCurve);

    // EC point representation
    ADD_TEST(testP256PointEncodeDecode);
    ADD_TEST(testBrainpoolPointEncodeDecode);
    ADD_TEST(testMalformedPointEncoding);
    ADD_TEST(testPointWrongCurve);
    ADD_TEST(testPointInvalidCoordinates);
    ADD_TEST(testPointInvalidSizes);

    // ECDH
    ADD_TEST(testP256ECDH);
    ADD_TEST(testBrainpoolECDH);
    ADD_TEST(testECDHInvalidPrivateKey);
    ADD_TEST(testECDHInvalidPeerPoint);
    ADD_TEST(testECDHWrongCurve);

    // DUOX ECC session key derivation
    ADD_TEST(testDUOXSessionKeyDerivation);
    ADD_TEST(testBrainpoolSessionKeyDerivation);
    ADD_TEST(testDUOXSessionKeyBinding);
    ADD_TEST(testDUOXSessionKeyDerivationInvalidInputs);
    ADD_TEST(testDUOXSessionKeyDerivationDeterministic);

    // ECDSA
    ADD_TEST(testP256ECDSASignVerify);
    ADD_TEST(testBrainpoolECDSASignVerify);
    ADD_TEST(testECDSAWrongMessage);
    ADD_TEST(testECDSAWrongSignature);
    ADD_TEST(testECDSAWrongPublicKey);
    ADD_TEST(testECDSAInvalidInputs);

    // ECDSA DER representation
    ADD_TEST(testECDSADERRoundTrip);
    ADD_TEST(testECDSADERMalformed);
    ADD_TEST(testECDSADERSignatureSizes);

    // PublicKey ownership
    ADD_TEST(testPublicKeyDefault);
    ADD_TEST(testPublicKeyConstruction);
    ADD_TEST(testPublicKeySet);
    ADD_TEST(testPublicKeyMoveConstruction);
    ADD_TEST(testPublicKeyMoveAssignment);

#undef ADD_TEST

    return suite.run();
}

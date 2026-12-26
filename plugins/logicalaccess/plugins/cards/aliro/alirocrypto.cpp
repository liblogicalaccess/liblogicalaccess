/**
 * \file alirocrypto.cpp
 * \brief Keys, signatures and secure channel of Aliro.
 */

#include <logicalaccess/plugins/cards/aliro/alirocrypto.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/aliro/alirotlv.hpp>
#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/crypto/signature_helper.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/obj_mac.h>

#include <memory>

namespace logicalaccess
{
namespace aliro
{
namespace
{
constexpr size_t TAG_SIZE        = 16;
constexpr size_t HASH_SIZE       = 32;
constexpr size_t COORDINATE_SIZE = 32;
constexpr size_t DERIVED_SIZE    = 160;
constexpr unsigned char NFC      = 0x5E;

/// Of the only supported version of the protocol: 1.0.
const ByteVector VERSION = {0x5C, 0x02, 0x01, 0x00};

void append(ByteVector &data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
}

void check(bool success, const char *message)
{
    EXCEPTION_ASSERT_WITH_LOG(success, LibLogicalAccessException, message);
}

ByteVector hmac(const ByteVector &key, const ByteVector &data)
{
    ByteVector result(HASH_SIZE);
    unsigned int size = 0;
    check(HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), data.data(),
               data.size(), result.data(), &size) != nullptr &&
              size == HASH_SIZE,
          "Can't compute a HMAC.");
    return result;
}

using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

CipherContext createCipher(const ByteVector &key, const ByteVector &iv, bool encrypt)
{
    check(key.size() == KEY_SIZE && iv.size() == 12, "Bad key size for AES-256-GCM.");
    CipherContext context(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    check(context && EVP_CipherInit_ex(context.get(), EVP_aes_256_gcm(), nullptr, key.data(),
                                       iv.data(), encrypt ? 1 : 0) == 1,
          "Can't initialize AES-256-GCM.");
    return context;
}

ByteVector counterIV(bool device, uint32_t &counter)
{
    // The specification stops the session far before the counter restarts.
    check(counter <= 0xFFFF, "Too many exchanges in the Aliro session.");
    ByteVector iv(12, 0x00);
    iv[7]  = device ? 1 : 0;
    iv[8]  = static_cast<unsigned char>(counter >> 24);
    iv[9]  = static_cast<unsigned char>(counter >> 16);
    iv[10] = static_cast<unsigned char>(counter >> 8);
    iv[11] = static_cast<unsigned char>(counter);
    ++counter;
    return iv;
}

ByteVector decryptAuthentic(const ByteVector &key, const ByteVector &iv,
                            const ByteVector &data)
{
    ByteVector plain;
    check(decryptGCM(key, iv, data, plain), "The data of the Aliro session are not authentic.");
    return plain;
}
}

KeyPair generateKeyPair()
{
    const auto keys = generateECKeyPair(CurveID::NIST_P256);
    return {keys.privateKey, encodeECPoint(CurveID::NIST_P256, keys.publicKey)};
}

ByteVector getPublicKey(const ByteVector &privateKey)
{
    check(privateKey.size() == KEY_SIZE, "An Aliro private key has 32 bytes.");
    const std::unique_ptr<EC_GROUP, decltype(&EC_GROUP_free)> group(
        EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1), &EC_GROUP_free);
    check(group != nullptr, "The P-256 curve isn't available.");
    const std::unique_ptr<EC_POINT, decltype(&EC_POINT_free)> point(
        EC_POINT_new(group.get()), &EC_POINT_free);
    const std::unique_ptr<BIGNUM, decltype(&BN_clear_free)> number(
        BN_bin2bn(privateKey.data(), static_cast<int>(privateKey.size()), nullptr),
        &BN_clear_free);
    check(point && number && !BN_is_zero(number.get()) &&
              BN_cmp(number.get(), EC_GROUP_get0_order(group.get())) < 0,
          "Bad Aliro private key.");
    ByteVector result(PUBLIC_KEY_SIZE);
    check(EC_POINT_mul(group.get(), point.get(), number.get(), nullptr, nullptr, nullptr) ==
                  1 &&
              EC_POINT_point2oct(group.get(), point.get(), POINT_CONVERSION_UNCOMPRESSED,
                                 result.data(), result.size(), nullptr) == result.size(),
          "Can't compute an Aliro public key.");
    return result;
}

ByteVector getX(const ByteVector &publicKey)
{
    check(publicKey.size() == PUBLIC_KEY_SIZE && publicKey[0] == 0x04 &&
              validateECPoint(CurveID::NIST_P256,
                              decodeECPoint(CurveID::NIST_P256, publicKey)),
          "Bad Aliro public key.");
    return ByteVector(publicKey.begin() + 1, publicKey.begin() + 1 + COORDINATE_SIZE);
}

ByteVector sign(const ByteVector &privateKey, const ByteVector &data)
{
    const auto signature = signECDSA(CurveID::NIST_P256, privateKey, data);
    auto result          = signature.r;
    append(result, signature.s);
    check(result.size() == 2 * COORDINATE_SIZE, "Bad size of an ECDSA signature.");
    return result;
}

bool verify(const ByteVector &publicKey, const ByteVector &data, const ByteVector &signature)
{
    getX(publicKey);
    return signature.size() == 2 * COORDINATE_SIZE &&
           SignatureHelper::verify_ecdsa("prime256v1", openssl::SHA256Hash(data), signature,
                                         publicKey);
}

ByteVector getKeySlot(const ByteVector &publicKey)
{
    auto hash = openssl::SHA1Hash(publicKey);
    hash.resize(8);
    return hash;
}

ByteVector hkdf(const ByteVector &key, const ByteVector &salt, const ByteVector &info,
                size_t length)
{
    auto extracted = hmac(salt.empty() ? ByteVector(HASH_SIZE, 0x00) : salt, key);
    ByteVector result;
    ByteVector block;
    security::SecureZeroGuard guard{&extracted, &block};
    for (unsigned char i = 1; result.size() < length; ++i)
    {
        append(block, info);
        block.push_back(i);
        block = hmac(extracted, block);
        append(result, block);
    }
    result.resize(length);
    return result;
}

ByteVector encryptGCM(const ByteVector &key, const ByteVector &iv, const ByteVector &data)
{
    const auto context = createCipher(key, iv, true);
    ByteVector result(data.size() + TAG_SIZE);
    int size = 0;
    int last = 0;
    check((data.empty() ||
           EVP_CipherUpdate(context.get(), result.data(), &size, data.data(),
                            static_cast<int>(data.size())) == 1) &&
              EVP_CipherFinal_ex(context.get(), result.data() + size, &last) == 1 &&
              EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG, TAG_SIZE,
                                  result.data() + data.size()) == 1,
          "Can't encrypt with AES-256-GCM.");
    return result;
}

bool decryptGCM(const ByteVector &key, const ByteVector &iv, const ByteVector &data,
                ByteVector &plain)
{
    plain.clear();
    if (data.size() < TAG_SIZE)
        return false;
    const auto context = createCipher(key, iv, false);
    const size_t size  = data.size() - TAG_SIZE;
    ByteVector tag(data.begin() + size, data.end());
    ByteVector result(size + 1); // Never empty, for its address
    int written        = 0;
    int last           = 0;
    const bool success = (size == 0 || EVP_CipherUpdate(context.get(), result.data(), &written,
                                                        data.data(),
                                                        static_cast<int>(size)) == 1) &&
                         EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG, TAG_SIZE,
                                             tag.data()) == 1 &&
                         EVP_CipherFinal_ex(context.get(), result.data() + written, &last) == 1;
    if (!success)
    {
        security::secureZeroBuffer(result);
        return false;
    }
    result.resize(size);
    plain = std::move(result);
    return true;
}

SecureChannel::SecureChannel(ByteVector readerKey, ByteVector deviceKey)
    : readerKey_(std::move(readerKey))
    , deviceKey_(std::move(deviceKey))
{
}

SecureChannel::~SecureChannel()
{
    security::secureZeroBuffer(readerKey_);
    security::secureZeroBuffer(deviceKey_);
}

ByteVector SecureChannel::encryptCommand(const ByteVector &data)
{
    return encryptGCM(readerKey_, counterIV(false, readerCounter_), data);
}

ByteVector SecureChannel::decryptResponse(const ByteVector &data)
{
    return decryptAuthentic(deviceKey_, counterIV(true, deviceCounter_), data);
}

ByteVector SecureChannel::decryptCommand(const ByteVector &data)
{
    return decryptAuthentic(readerKey_, counterIV(false, readerCounter_), data);
}

ByteVector SecureChannel::encryptResponse(const ByteVector &data)
{
    return encryptGCM(deviceKey_, counterIV(true, deviceCounter_), data);
}

ByteVector Transaction::getSignedData(const ByteVector &usage) const
{
    ByteVector data;
    append(data, encodeTLV(0x4D, readerIdentifier));
    append(data, encodeTLV(0x86, getX(deviceEphemeralKey)));
    append(data, encodeTLV(0x87, getX(readerEphemeralKey)));
    append(data, encodeTLV(0x4C, identifier));
    append(data, encodeTLV(0x93, usage));
    return data;
}

ByteVector Transaction::getReaderSignedData() const
{
    return getSignedData({0x41, 0x5D, 0x95, 0x69});
}

ByteVector Transaction::getDeviceSignedData() const
{
    return getSignedData({0x4E, 0x88, 0x7B, 0x4C});
}

ByteVector Transaction::getSalt(const std::string &label,
                                const ByteVector &credentialPublicKey) const
{
    auto salt = getX(groupPublicKey);
    salt.insert(salt.end(), label.begin(), label.end());
    append(salt, readerIdentifier);
    salt.push_back(NFC);
    append(salt, VERSION);
    append(salt, getX(readerEphemeralKey));
    append(salt, identifier);
    append(salt, flags);
    append(salt, proprietaryInformation);
    if (!credentialPublicKey.empty())
        append(salt, getX(credentialPublicKey));
    return salt;
}

ByteVector Transaction::getInfo() const
{
    auto info = getX(deviceEphemeralKey);
    append(info, commandExtension);
    append(info, responseExtension);
    return info;
}

ByteVector Transaction::deriveSharedKey(const ByteVector &ephemeralPrivateKey,
                                        const ByteVector &otherPublicKey) const
{
    getX(otherPublicKey);
    // The X9.63 function, with only one block.
    auto data = deriveECDHSharedSecret(CurveID::NIST_P256, ephemeralPrivateKey,
                                       decodeECPoint(CurveID::NIST_P256, otherPublicKey));
    security::SecureZeroGuard guard{&data};
    append(data, {0x00, 0x00, 0x00, 0x01});
    append(data, identifier);
    return openssl::SHA256Hash(data);
}

ByteVector Transaction::deriveStandardKeys(const ByteVector &sharedKey) const
{
    return hkdf(sharedKey, getSalt("Volatile****", {}), getInfo(), DERIVED_SIZE);
}

ByteVector Transaction::derivePersistentKey(const ByteVector &sharedKey,
                                            const ByteVector &credentialPublicKey) const
{
    return hkdf(sharedKey, getSalt("Persistent**", credentialPublicKey), getInfo(), KEY_SIZE);
}

ByteVector Transaction::deriveFastKeys(const ByteVector &persistentKey,
                                       const ByteVector &credentialPublicKey) const
{
    return hkdf(persistentKey, getSalt("VolatileFast", credentialPublicKey), getInfo(),
                DERIVED_SIZE);
}

ByteVector getDerivedKey(const ByteVector &keys, size_t index)
{
    check((index + 1) * KEY_SIZE <= keys.size(), "Unknown Aliro session key.");
    const auto begin = keys.begin() + index * KEY_SIZE;
    return ByteVector(begin, begin + KEY_SIZE);
}

ByteVector deriveStepUpKey(const ByteVector &stepUpKey, bool reader)
{
    const std::string info = reader ? "SKReader" : "SKDevice";
    return hkdf(stepUpKey, {}, ByteVector(info.begin(), info.end()), KEY_SIZE);
}
}
}

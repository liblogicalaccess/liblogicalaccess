#pragma once

#include "desfire_test_vectors.hpp"

#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekeyauthentication.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/plugins/cards/duox/duoxcrypto.hpp>
#include <logicalaccess/plugins/cards/duox/duoxtypes.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>

namespace
{
using namespace logicalaccess;

inline ByteVector makeRndB()
{
    return {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
            0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
}

inline ByteVector ev1SessionKey(const ByteVector &rnda, const ByteVector &rndb)
{
    ByteVector result;
    result.insert(result.end(), rnda.begin(), rnda.begin() + 4);
    result.insert(result.end(), rndb.begin(), rndb.begin() + 4);
    result.insert(result.end(), rnda.begin() + 12, rnda.end());
    result.insert(result.end(), rndb.begin() + 12, rndb.end());
    return result;
}

class ExternalAESStorage : public KeyStorage
{
  public:
    explicit ExternalAESStorage(ByteVector secret) : secret_(std::move(secret)) {}
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "ExternalAESStorage"; }
    bool supportsAES() const override { return true; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key>) override
    {
        ++encryptions;
        return AESHelper::AESEncrypt(data, secret_, iv);
    }
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key>) override
    {
        ++decryptions;
        return AESHelper::AESDecrypt(data, secret_, iv);
    }
    ByteVector aesCmac(const ByteVector &data, std::shared_ptr<Key> key) override
    {
        if (invalidCmac)
            return ByteVector(15, 0);
        if (nativeCmac)
        {
            ++macs;
            return openssl::CMACCrypto::cmac(secret_, "aes", data, {});
        }
        return KeyStorage::aesCmac(data, key);
    }
    int encryptions = 0;
    int decryptions = 0;
    int macs = 0;
    bool invalidCmac = false;
    bool nativeCmac = false;
  private:
    ByteVector secret_;
};

class EndToEndEV2Storage : public KeyStorage, public DESFireKeyAuthentication
{
  public:
    explicit EndToEndEV2Storage(ByteVector secret) : secret_(std::move(secret)) {}
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "EndToEndEV2Storage"; }

    bool supportsAuthentication(DESFireAuthenticationMode mode) const override
    {
        return mode == DESFireAuthenticationMode::EV2First ||
               mode == DESFireAuthenticationMode::EV1NativeAES ||
               mode == DESFireAuthenticationMode::ISO7816 ||
               mode == DESFireAuthenticationMode::DUOXFirst ||
               mode == DESFireAuthenticationMode::DUOXNonFirst;
    }

    DESFireAuthenticationResult authenticate(
        DESFireAuthenticationMode mode, std::uint8_t keyno,
        std::shared_ptr<DESFireKey> key, const ByteVector &diversification,
        const Exchange &exchange, std::shared_ptr<ISO7816Commands> isoCommands,
        const DESFireAuthenticationOptions &options) override
    {
        ++calls;
        lastKey = key;
        lastDiversification = diversification;
        lastMode = mode;
        lastAlgorithm = options.algorithm;
        lastOptions = options;
        if (fail)
            throw std::runtime_error("Simulated authentication failure");
        if (invalidResult)
            return {};

        const ByteVector rnda(16, 0x37);
        if (mode == DESFireAuthenticationMode::EV1NativeAES)
        {
            const auto first = exchange(DFEV1_INS_AUTHENTICATE_AES, {keyno});
            if (first.getSW2() != DF_INS_ADDITIONAL_FRAME)
                throw std::runtime_error("Unexpected EV1 authentication status");
            const auto rndb = AESHelper::AESDecrypt(first.getData(), secret_, {});
            ByteVector rotated = rndb;
            std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
            ByteVector challenge = rnda;
            challenge.insert(challenge.end(), rotated.begin(), rotated.end());
            const auto encrypted = AESHelper::AESEncrypt(challenge, secret_, first.getData());
            const auto second = exchange(DF_INS_ADDITIONAL_FRAME, encrypted);
            const ByteVector iv(encrypted.end() - 16, encrypted.end());
            const auto received = AESHelper::AESDecrypt(second.getData(), secret_, iv);
            rotated = rnda;
            std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
            if (received != rotated)
                throw std::runtime_error("Invalid EV1 authentication response");
            key->setData(ByteVector(16, 0xa5));
            return {ev1SessionKey(rnda, rndb), {}, {}, 0};
        }
        if (mode == DESFireAuthenticationMode::ISO7816)
        {
            if (!isoCommands || options.algorithm != DF_ALG_AES)
                throw std::runtime_error("Unexpected ISO authentication parameters");
            const auto rndb = isoCommands->getChallenge(16);
            ByteVector challenge = rnda;
            challenge.insert(challenge.end(), rndb.begin(), rndb.end());
            const auto encrypted = AESHelper::AESEncrypt(challenge, secret_, {});
            isoCommands->externalAuthenticate(options.algorithm, options.isPiccMasterKey, keyno, encrypted);
            const ByteVector rnd2(16, 0x24);
            const auto response = isoCommands->internalAuthenticate(options.algorithm, options.isPiccMasterKey, keyno, rnd2, 32);
            const ByteVector iv(encrypted.end() - 16, encrypted.end());
            const auto clear = AESHelper::AESDecrypt(response, secret_, iv);
            if (clear.size() != 32 || !std::equal(rnd2.begin(), rnd2.end(), clear.begin() + 16))
                throw std::runtime_error("Invalid ISO authentication response");
            return {ev1SessionKey(rnda, ByteVector(clear.begin(), clear.begin() + 16)), {}, {}, 0};
        }
        if (mode == DESFireAuthenticationMode::DUOXFirst ||
            mode == DESFireAuthenticationMode::DUOXNonFirst)
        {
            const bool firstAuth = mode == DESFireAuthenticationMode::DUOXFirst;
            ByteVector command = {static_cast<std::uint8_t>(
                keyno | (options.secondaryApplication ? duox::authentication::KEYNO_SECONDARY_APPLICATION : 0))};
            if (firstAuth)
            {
                command.push_back(static_cast<std::uint8_t>(options.pcdCapabilities.size()));
                command.insert(command.end(), options.pcdCapabilities.begin(), options.pcdCapabilities.end());
            }
            const auto first = exchange(firstAuth ? DFEV2_INS_AUTHENTICATE_EV2_FIRST
                                                  : duox::ins::AUTHENTICATE_EV2_NON_FIRST, command);
            if (first.getSW2() != DF_INS_ADDITIONAL_FRAME)
                throw std::runtime_error("Unexpected DUOX authentication status");
            const auto rndb = AESHelper::AESDecrypt(first.getData(), secret_, {});
            const auto challenge = DESFireEV2Crypto::get_challenge_response(rndb, rnda);
            const auto second = exchange(DF_INS_ADDITIONAL_FRAME,
                                         AESHelper::AESEncrypt(challenge, secret_, {}));
            const auto clear = AESHelper::AESDecrypt(second.getData(), secret_, {});
            ByteVector ti;
            if (firstAuth)
            {
                ti = DESFireEV2Crypto::auth_ev2_part2(clear, rnda);
                ByteVector expectedCaps = options.pcdCapabilities;
                expectedCaps.resize(6, 0);
                if (!std::equal(expectedCaps.begin(), expectedCaps.end(), clear.begin() + 26))
                    throw std::runtime_error("Invalid DUOX capabilities");
            }
            else
            {
                auto expected = rnda;
                std::rotate(expected.begin(), expected.begin() + 1, expected.end());
                if (clear != expected)
                    throw std::runtime_error("Invalid DUOX authentication response");
            }
            DUOXCrypto crypto;
            const auto session = crypto.deriveSessionKeys(secret_, rnda, rndb);
            return {session.first, session.second, ti, 0};
        }
        const auto first = exchange(DFEV2_INS_AUTHENTICATE_EV2_FIRST, {keyno, 0});
        const auto rndb = AESHelper::AESDecrypt(first.getData(), secret_, {});
        const auto challenge = DESFireEV2Crypto::get_challenge_response(rndb, rnda);
        const auto second = exchange(DF_INS_ADDITIONAL_FRAME,
                                     AESHelper::AESEncrypt(challenge, secret_, {}));
        const auto clear = AESHelper::AESDecrypt(second.getData(), secret_, {});
        const auto ti = DESFireEV2Crypto::auth_ev2_part2(clear, rnda);
        DESFireEV2Crypto crypto;
        crypto.generateSessionKey(secret_, rnda, rndb);
        key->setData(ByteVector(16, 0xa5));
        return {crypto.d_sessionKey, crypto.d_macSessionKey, ti, 0};
    }

    int calls = 0;
    std::weak_ptr<DESFireKey> lastKey;
    ByteVector lastDiversification;
    DESFireAuthenticationMode lastMode = DESFireAuthenticationMode::Legacy;
    DESFireISOAlgorithm lastAlgorithm = DF_ALG_BY_CONTEXT;
    DESFireAuthenticationOptions lastOptions;
    bool fail = false;
    bool invalidResult = false;

  private:
    ByteVector secret_;
};

class ExternalDiversifyingStorage : public ExternalAESStorage
{
  public:
    ExternalDiversifyingStorage(ByteVector master, ByteVector derived, ByteVector input)
        : ExternalAESStorage(std::move(master)), derived_(std::move(derived)), input_(std::move(input)) {}

    void diversifyKey(std::shared_ptr<Key> key, const ByteVector &input) override
    {
        if (input != input_)
            throw std::runtime_error("Unexpected diversification input");
        ++diversifications;
        derivedStorage = std::make_shared<ExternalAESStorage>(derived_);
        key->setKeyStorage(derivedStorage);
    }

    int diversifications = 0;
    std::shared_ptr<ExternalAESStorage> derivedStorage;

  private:
    ByteVector derived_;
    ByteVector input_;
};

class EmptyInputDiversification : public NXPAV2KeyDiversification
{
  public:
    void initDiversification(ByteVector, unsigned int, std::shared_ptr<Key>,
                             unsigned char, ByteVector &input) override
    {
        input.clear();
    }
};

struct AESAuthenticationCase
{
    std::shared_ptr<DESFireKey> key;
    ByteVector secret;
};

inline AESAuthenticationCase makeAuthenticationCase(int variant)
{
    const ByteVector master(16, 0x55);
    const ByteVector input = {1, 2, 3, 4};
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    ByteVector secret = master;
    if (variant < 2)
    {
        key->setData(master);
        if (variant == 1)
        {
            auto diversification = std::make_shared<NXPAV2KeyDiversification>(input);
            key->setKeyDiversification(diversification);
            secret = diversification->getDiversifiedKey(key, input);
        }
    }
    else if (variant == 2)
    {
        key->setKeyStorage(std::make_shared<ExternalAESStorage>(master));
    }
    else if (variant == 3)
    {
        secret = makeKey();
        key->setKeyStorage(std::make_shared<ExternalDiversifyingStorage>(master, secret, input));
        key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
    }
    else
    {
        key->setKeyStorage(std::make_shared<ExternalAESStorage>(master));
        key->setKeyDiversification(std::make_shared<EmptyInputDiversification>());
    }
    return {key, secret};
}
} // namespace

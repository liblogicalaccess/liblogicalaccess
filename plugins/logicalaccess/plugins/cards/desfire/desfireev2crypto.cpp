#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <tuple>

#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/crypto/aes_symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/aes_initialization_vector.hpp>
#include <logicalaccess/plugins/crypto/aes_initialization_vector.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/key.hpp>

namespace logicalaccess
{
ByteVector DESFireEV2Crypto::get_challenge_response(ByteVector rndb,
                                                    const ByteVector &rnda)
{
    std::rotate(rndb.begin(), rndb.begin() + 1, rndb.end());

    auto full = rnda;
    full.insert(full.end(), rndb.begin(), rndb.end());
    return full;
}

ByteVector DESFireEV2Crypto::auth_ev2_part2(const ByteVector &data,
                                            const ByteVector &rnda)
{
    auto TI    = ByteVector(data.begin(), data.begin() + 4);
    auto rnda2 = ByteVector(data.begin() + 4, data.begin() + 20);

    // We ignore the 6 + 6 bytes of PCD/PICC capabilities.
    std::rotate(rnda2.rbegin(), rnda2.rbegin() + 1, rnda2.rend());
    EXCEPTION_ASSERT_WITH_LOG(rnda == rnda2, LibLogicalAccessException,
                              "RNDA and RNDA' don't match. The card may be invalid.");

    return TI;
}

std::tuple<ByteVector, ByteVector> DESFireEV2Crypto::getSV(const ByteVector &rnda,
                                                           const ByteVector &rndb,
                                                           std::uint16_t counter,
                                                           std::uint16_t length)
{
    ByteVector SV1;
    ByteVector kdf_SV1_input = {0xA5, 0x5A, static_cast<uint8_t>(counter >> 8),
                                static_cast<uint8_t>(counter), static_cast<uint8_t>(length >> 8),
                                static_cast<uint8_t>(length)};
    ByteVector kdf_SV2_input = kdf_SV1_input;
    kdf_SV2_input[0] = 0x5A;
    kdf_SV2_input[1] = 0xA5;


    // SV1
    SV1.insert(SV1.end(), rnda.begin(), rnda.begin() + 2);
    SV1.insert(SV1.end(), rnda.begin() + 2, rnda.begin() + 8);

    for (unsigned char x = 0; x <= 5; ++x)
    {
        SV1[x + 2] ^= rndb[x];
    }

    SV1.insert(SV1.end(), rndb.begin() + 6, rndb.end());
    SV1.insert(SV1.end(), rnda.begin() + 8, rnda.end());

    // SV2
    ByteVector SV2 = SV1;

    SV1.insert(SV1.begin(), kdf_SV1_input.begin(), kdf_SV1_input.end());
    SV2.insert(SV2.begin(), kdf_SV2_input.begin(), kdf_SV2_input.end());

    return std::tuple<ByteVector, ByteVector>(SV1, SV2);
}

void DESFireEV2Crypto::generateSessionKey(const ByteVector &key_data,
                                          const ByteVector &rnda, const ByteVector &rndb)
{
    generateSessionKey(rnda, rndb, [&key_data](const ByteVector &data) {
        return openssl::CMACCrypto::cmac(key_data, "aes", data, {});
    }, key_data.size());
}

void DESFireEV2Crypto::generateSessionKey(std::shared_ptr<Key> key,
                                          const ByteVector &rnda, const ByteVector &rndb)
{
    EXCEPTION_ASSERT_WITH_LOG(key, LibLogicalAccessException, "Missing EV2 authentication key.");
    generateSessionKey(rnda, rndb, [key](const ByteVector &data) {
        return AESCryptoService().aes_cmac(data, key);
    }, key->getLength());
}

void DESFireEV2Crypto::generateSessionKey(
    const ByteVector &rnda, const ByteVector &rndb,
    const std::function<ByteVector(const ByteVector &)> &cmac, std::size_t sessionKeySize)
{
    EXCEPTION_ASSERT_WITH_LOG(rnda.size() == 16 && rndb.size() == 16 && cmac &&
                              (sessionKeySize == 16 || sessionKeySize == 32),
                              LibLogicalAccessException, "Invalid EV2 session key input.");
    const auto deriveBlock = [&cmac](const ByteVector &input) {
        const ByteVector block = cmac(input);
        EXCEPTION_ASSERT_WITH_LOG(block.size() == 16, LibLogicalAccessException,
                                  "Invalid EV2 session key CMAC block length.");
        return block;
    };
    const auto length = static_cast<std::uint16_t>(sessionKeySize * 8);
    const auto sv = getSV(rnda, rndb, 1, length);
    ByteVector sessionKey = deriveBlock(std::get<0>(sv));
    ByteVector macSessionKey = deriveBlock(std::get<1>(sv));
    if (sessionKeySize == 32)
    {
        const auto sv2 = getSV(rnda, rndb, 2, length);
        const auto encBlock = deriveBlock(std::get<0>(sv2));
        const auto macBlock = deriveBlock(std::get<1>(sv2));
        sessionKey.insert(sessionKey.end(), encBlock.begin(), encBlock.end());
        macSessionKey.insert(macSessionKey.end(), macBlock.begin(), macBlock.end());
    }

    d_sessionKey = sessionKey;
    d_macSessionKey = macSessionKey;
    cmdctr_ = 0;
    d_cipher.reset(new openssl::AESCipher());
    d_mac_size   = 8;
}

ByteVector DESFireEV2Crypto::truncateMAC(const ByteVector &full_mac)
{
    EXCEPTION_ASSERT_WITH_LOG(full_mac.size() % 2U == 0U,
        LibLogicalAccessException, "DESFire EV2 : Unexpected AES-CMAC size.");

    ByteVector truncated(full_mac.size() / 2U);

    for (std::size_t i = 0U; i < truncated.size(); ++i)
        truncated[i] = full_mac[(2U * i) + 1U];

    return truncated;
}

ByteVector DESFireEV2Crypto::getIVEncrypt(bool cmdData)
{
    // Calcul IV for encrypt
    const auto isokey = std::make_shared<openssl::AESSymmetricKey>(
        openssl::AESSymmetricKey::createFromData(d_sessionKey));
    const auto iv = std::make_shared<openssl::AESInitializationVector>(
        openssl::AESInitializationVector::createNull());
    auto cipher = std::make_shared<openssl::AESCipher>(
        openssl::OpenSSLSymmetricCipher::ENC_MODE_ECB);

    ByteVector cmdCtrVector, IV;
    //CmdData or RespData
    const ByteVector label = cmdData ? ByteVector{0xA5, 0x5A} : ByteVector{0x5A, 0xA5};

    ByteVector IVdata = label;

    IVdata.insert(IVdata.end(), ti_.begin(), ti_.end()); // TI
    BufferHelper::setUInt16(cmdCtrVector, cmdctr_);
    IVdata.insert(IVdata.end(), cmdCtrVector.begin(), cmdCtrVector.end()); // CMDCtr
    IVdata.resize(cipher->getBlockSize());

    cipher->cipher(IVdata, IV, *isokey, *iv, false);

    return IV;
}

ByteVector DESFireEV2Crypto::generateMAC(unsigned char cmd, const ByteVector &buf)
{
    if (!usesEV2Crypto(d_auth_method))
        return DESFireCrypto::generateMAC(cmd, buf);

    ByteVector command, cmdCtrVector;
    auto do_mac = ByteVector{};
    do_mac.push_back(cmd);
    BufferHelper::setUInt16(cmdCtrVector, cmdctr_);
    do_mac.insert(do_mac.end(), cmdCtrVector.begin(), cmdCtrVector.end()); // CMDCtr
    do_mac.insert(do_mac.end(), ti_.begin(), ti_.end());                   // TI
    do_mac.insert(do_mac.end(), buf.begin(), buf.end());                   // CMD Data

    auto mac = openssl::CMACCrypto::cmac(d_macSessionKey, "aes", do_mac, {});
    mac = truncateMAC(mac);

    command.insert(command.end(), mac.begin(), mac.begin() + d_mac_size);

    return command;
}

bool DESFireEV2Crypto::verifyMAC(bool end, const ByteVector &data)
{
    if (!usesEV2Crypto(d_auth_method))
        return DESFireCrypto::verifyMAC(end, data);

    if (!data.empty())
        d_buf.insert(d_buf.end(), data.begin(), data.end());

    if (!end)
        return true;

    LOG(LogLevel::INFOS) << "Running VerifyMAC on buffer: " << d_buf;

    if (d_buf.size() < d_mac_size)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "verifyMAC buffer param is too small.");

    const ByteVector mac(d_buf.end() - d_mac_size, d_buf.end());
    const ByteVector respData(d_buf.begin(), d_buf.end() - d_mac_size);
    d_buf.clear();

    ++cmdctr_;

    const auto expectedMac = generateMAC(0x00, respData);

    if (!std::equal(expectedMac.begin(), expectedMac.begin() + d_mac_size, mac.begin()))
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "verifyMAC command MAC answer has an unexpected value.");

    return true;
}

ByteVector DESFireEV2Crypto::desfireEncrypt(const ByteVector &data, const ByteVector &param, bool calccrc)
{
    if (!usesEV2Crypto(d_auth_method))
        return DESFireCrypto::desfireEncrypt(data, param, calccrc);

    ByteVector encdata;

    // An empty command payload remains empty
    // No padding and no AES encryption are performed
    if (!data.empty())
    {
        const auto IV = getIVEncrypt(true);

        const auto isokey = std::make_shared<openssl::AESSymmetricKey>(
            openssl::AESSymmetricKey::createFromData(d_sessionKey));
        const auto iv = std::make_shared<openssl::AESInitializationVector>(
            openssl::AESInitializationVector::createFromData(IV));

        ByteVector dataCalc = data;

        const std::size_t blockSize = d_cipher->getBlockSize();

        dataCalc.push_back(0x80);

        const std::size_t remainder = dataCalc.size() % blockSize;

        if (remainder != 0)
            dataCalc.resize(dataCalc.size() + (blockSize - remainder), 0x00);

        d_cipher->cipher(dataCalc, encdata, *isokey, *iv, false);
    }

    ByteVector macData = encdata;

    if (param.size() > 1)
        macData.insert(macData.begin(), param.begin() + 1, param.end());
    const auto mac = generateMAC(param[0], macData);
    ByteVector result = encdata;
    result.insert(result.end(), mac.begin(), mac.end());

    return result;
}

ByteVector DESFireEV2Crypto::desfireDecrypt(std::size_t length)
{
    if (!usesEV2Crypto(d_auth_method))
        return DESFireCrypto::desfireDecrypt(length);

    const ByteVector response = d_buf;

    EXCEPTION_ASSERT_WITH_LOG(response.size() >= d_mac_size,
        LibLogicalAccessException, "DESFire EV2 : Response is shorter than the expected MAC.");

    verifyMAC(true, ByteVector{}); // Verify the response MAC before decrypting its payload

    const std::size_t encryptedLength = response.size() - d_mac_size;

    if (encryptedLength == 0U) // MAC-only response
        return ByteVector{};

    const ByteVector encryptedData(response.begin(), response.begin() + encryptedLength);
    const auto IV = getIVEncrypt(false);
    // Decipher
    const auto isokey = std::make_shared<openssl::AESSymmetricKey>(
        openssl::AESSymmetricKey::createFromData(d_sessionKey));
    const auto iv = std::make_shared<openssl::AESInitializationVector>(
        openssl::AESInitializationVector::createFromData(IV));
    
    ByteVector data;
    d_cipher->decipher(encryptedData, data, *isokey, *iv, false);

    if (length != 0U)
    {
        EXCEPTION_ASSERT_WITH_LOG(data.size() >= length,
            LibLogicalAccessException, "DESFire EV2 : Decrypted buffer is smaller than the expected length.");

        data.resize(length);
        return data;
    }

    // Remove ISO/IEC 7816-4 padding safely : trailing 0x00 bytes followed by a 0x80 marker.
    std::size_t unpaddedLength = data.size();

    while (unpaddedLength > 0U && data[unpaddedLength - 1U] == 0x00U)
        --unpaddedLength;

    EXCEPTION_ASSERT_WITH_LOG(unpaddedLength > 0U && data[unpaddedLength - 1U] == 0x80U,
        LibLogicalAccessException, "DESFire EV2 : Invalid ISO/IEC 7816-4 padding.");

    // Exclude the 0x80 marker and trailing zeros
    data.resize(unpaddedLength - 1U);

    return data;
}

ByteVector DESFireEV2Crypto::changeKey_PICC(unsigned char keyno,
                                            ByteVector oldKeyDiversify,
                                            std::shared_ptr<DESFireKey> newkey,
                                            ByteVector newKeyDiversify,
                                            unsigned char keysetno)
{
    const unsigned char keyno_only = static_cast<unsigned char>(keyno & 0x3F);
    if (!usesEV2Crypto(d_auth_method) || (keyno_only == d_currentKeyNo && !keysetno)) // ChangeKeyEV2
        return DESFireCrypto::changeKey_PICC(keyno, oldKeyDiversify, newkey, newKeyDiversify, keysetno);

    // We only handle when keys number are different here
    LOG(LogLevel::INFOS) << "Init change key on PICC...";
    ByteVector oldkeydiv, newkeydiv;
    oldkeydiv.resize(16, 0x00);
    newkeydiv.resize(16, 0x00);
    // Get keyno only, in case of master card key
    getKey(keysetno, keyno, oldKeyDiversify, oldkeydiv);
    getKey(newkey, newKeyDiversify, newkeydiv);

    ByteVector encCryptogram;
    for (unsigned int i = 0; i < newkeydiv.size(); ++i)
    {
        encCryptogram.push_back(static_cast<unsigned char>(oldkeydiv[i] ^ newkeydiv[i]));
    }

    if (newkey->getKeyType() == DF_KEY_AES)
    {
        // For AES, add key version.
        encCryptogram.push_back(newkey->getKeyVersion());
    }

    const uint32_t crc = desfire_crc32(&newkeydiv[0], newkeydiv.size());
    encCryptogram.push_back(static_cast<unsigned char>(crc & 0xff));
    encCryptogram.push_back(static_cast<unsigned char>((crc & 0xff00) >> 8));
    encCryptogram.push_back(static_cast<unsigned char>((crc & 0xff0000) >> 16));
    encCryptogram.push_back(static_cast<unsigned char>((crc & 0xff000000) >> 24));

    auto param = ByteVector({DF_INS_CHANGE_KEY, keyno});
    if (keysetno != 0) // ChangeKeyEV2
    {
        param[0] = DFEV2_INS_CHANGEKEY_EV2;
        param.insert(param.begin() + 1, keysetno);
    }
    ByteVector cryptogram = desfireEncrypt(encCryptogram, param);

    return cryptogram;
}

void DESFireEV2Crypto::duplicateCurrentKeySet(std::uint8_t keySetNb)
{
    duplicateKeySet(0, keySetNb);
}

void DESFireEV2Crypto::setKeySetCryptoType(std::uint8_t keySetNb, DESFireKeyType cryptoMethod)
{
    for (auto &&key : d_keys)
    {
        if (std::get<0>(key.first) == d_currentAid && std::get<1>(key.first) == keySetNb)
            key.second->setKeyType(cryptoMethod);
    }
}

void DESFireEV2Crypto::duplicateKeySet(std::uint8_t keySetNbToDuplicate, std::uint8_t keySetNb)
{
    uint8_t nbKeys = 0;
    for (auto &&key : d_keys)
    {
        if (std::get<0>(key.first) == d_currentAid &&
            std::get<1>(key.first) == keySetNbToDuplicate)
        {
            const uint8_t tmp = std::get<2>(key.first);
            if (nbKeys < tmp)
                nbKeys = tmp;
        }
    }

    for (auto x = 0; x <= nbKeys; ++x)
    {
        auto oIndex = std::make_tuple(d_currentAid, keySetNbToDuplicate, x);
        if (d_keys.find(oIndex) != d_keys.end())
            d_keys[std::make_tuple(d_currentAid, keySetNb, x)] = std::make_shared<DESFireKey>(*d_keys[oIndex]);
    }
}

void DESFireEV2Crypto::invalidateAuthentication()
{
    // Wipe authentication and session-sensitive material before releasing it
    auto secureClear = [](ByteVector &v)
    {
        logicalaccess::security::secureZeroBuffer(v);
        v.clear();
    };

    // Session keys and authentication key
    secureClear(d_sessionKey);
    secureClear(d_macSessionKey);
    secureClear(d_authkey);

    // Authentication nonces
    secureClear(d_rndA);
    secureClear(d_rndB);

    // EV2 transaction state
    secureClear(ti_);
    cmdctr_ = 0;

    // Secure-messaging and chaining state
    secureClear(d_lastIV);
    secureClear(d_last_left);

    // Pending protocol data
    secureClear(d_buf);

    // No authenticated cipher remains.
    d_cipher.reset();

    // Return to the unauthenticated/default protocol state
    d_auth_method  = CM_LEGACY;
    d_currentKeyNo = 0;
    d_mac_size     = 4;

    // Keep d_currentAid and d_keys intact because it's selection state, not authentication state
}

void DESFireEV2Crypto::initializeSecureMessagingState()
{
    cmdctr_ = 0;
    d_cipher.reset(new openssl::AESCipher());
    d_mac_size = 8;
}

} // namespace logicalaccess

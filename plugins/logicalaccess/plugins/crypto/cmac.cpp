#include <vector>
#include <memory>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/aes_symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/aes_initialization_vector.hpp>
#include <logicalaccess/plugins/crypto/des_symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/des_initialization_vector.hpp>
#include <logicalaccess/bufferhelper.hpp>

namespace logicalaccess
{
namespace openssl
{
namespace
{
ByteVector finishCmac(const ByteVector &data, const ByteVector &iv, ByteVector L,
                      unsigned int blockSize, unsigned int paddingSize, bool forceK2Use,
                      const CMACCrypto::CBCEncrypt &encrypt)
{
    EXCEPTION_ASSERT_WITH_LOG(L.size() == blockSize, LibLogicalAccessException,
                              "Invalid CMAC subkey block length.");
    const unsigned char rb = blockSize == 8 ? 0x1b : 0x87;
    const ByteVector k1 = CMACCrypto::shift_string(L, (L[0] & 0x80) ? rb : 0x00);
    const ByteVector k2 = CMACCrypto::shift_string(k1, (k1[0] & 0x80) ? rb : 0x00);

    if (paddingSize == 0)
        paddingSize = blockSize;
    size_t pad = (paddingSize - (data.size() % paddingSize)) % paddingSize;
    if (data.empty())
        pad = paddingSize;

    ByteVector padded = data;
    if (pad > 0)
    {
        padded.push_back(0x80);
        padded.resize(padded.size() + pad - 1, 0x00);
    }

    const ByteVector &subkey = (pad == 0 && !forceK2Use) ? k1 : k2;
    EXCEPTION_ASSERT_WITH_LOG(padded.size() >= subkey.size(), LibLogicalAccessException,
                              "Invalid CMAC padding size.");
    for (size_t i = 0; i < subkey.size(); ++i)
        padded[padded.size() - subkey.size() + i] ^= subkey[i];

    ByteVector result = encrypt(padded, iv);
    EXCEPTION_ASSERT_WITH_LOG(result.size() == padded.size(), LibLogicalAccessException,
                              "Invalid CMAC encryption result length.");
    return ByteVector(result.end() - blockSize, result.end());
}
}

ByteVector CMACCrypto::aesCmac(const ByteVector &data, const CBCEncrypt &encrypt,
                               unsigned int paddingSize, bool forceK2Use)
{
    EXCEPTION_ASSERT_WITH_LOG(static_cast<bool>(encrypt), LibLogicalAccessException,
                              "Missing AES-CMAC encryption operation.");
    EXCEPTION_ASSERT_WITH_LOG(paddingSize == 0 || paddingSize % 16 == 0,
                              LibLogicalAccessException, "Invalid AES-CMAC padding size.");
    const ByteVector zero(16, 0);
    return finishCmac(data, zero, encrypt(zero, zero), 16, paddingSize, forceK2Use, encrypt);
}

ByteVector CMACCrypto::cmac(const ByteVector &key, std::string crypto,
                            const ByteVector &data, const ByteVector &iv,
                            int padding_size)
{
    std::shared_ptr<OpenSSLSymmetricCipher> cipherMAC;
    if (crypto == "des" || crypto == "3des")
    {
        cipherMAC.reset(new DESCipher(OpenSSLSymmetricCipher::ENC_MODE_CBC));
    }
    else if (crypto == "aes")
    {
        cipherMAC.reset(new AESCipher(OpenSSLSymmetricCipher::ENC_MODE_CBC));
    }
    else
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Wrong crypto mechanism: " + crypto);
    }

    return CMACCrypto::cmac(key, cipherMAC, data, iv, padding_size);
}

ByteVector CMACCrypto::cmac(const ByteVector &key,
                            std::shared_ptr<SymmetricCipher> cipherMAC,
                            const ByteVector &data, const ByteVector &lastIV,
                            unsigned int padding_size, bool forceK2Use)
{
    std::shared_ptr<OpenSSLSymmetricCipher> cipherK1K2;

    std::shared_ptr<SymmetricKey> symkey;
    std::shared_ptr<InitializationVector> iv;
    // 3DES
    if (std::dynamic_pointer_cast<DESCipher>(cipherMAC))
    {
        cipherK1K2.reset(new DESCipher(OpenSSLSymmetricCipher::ENC_MODE_ECB));

        symkey.reset(new DESSymmetricKey(DESSymmetricKey::createFromData(key)));
        iv.reset(new DESInitializationVector(DESInitializationVector::createNull()));
    }
    // AES
    else
    {
        cipherK1K2.reset(new AESCipher(OpenSSLSymmetricCipher::ENC_MODE_ECB));

        symkey.reset(new AESSymmetricKey(AESSymmetricKey::createFromData(key)));
        iv.reset(new AESInitializationVector(AESInitializationVector::createNull()));
    }

    ByteVector blankbuf;
    blankbuf.resize(cipherK1K2->getBlockSize(), 0x00);
    ByteVector L;
    cipherK1K2->cipher(blankbuf, L, *symkey.get(), *iv.get(), false);

    return finishCmac(data, lastIV, L, cipherMAC->getBlockSize(), padding_size,
                      forceK2Use,
                      [cipherMAC, symkey, iv](const ByteVector &padded, const ByteVector &initialIV) {
                          std::shared_ptr<InitializationVector> selectedIV = iv;
                          if (!initialIV.empty())
                          {
                              if (std::dynamic_pointer_cast<DESCipher>(cipherMAC))
                                  selectedIV.reset(new DESInitializationVector(
                                      DESInitializationVector::createFromData(initialIV)));
                              else
                                  selectedIV.reset(new AESInitializationVector(
                                      AESInitializationVector::createFromData(initialIV)));
                          }
                          ByteVector result;
                          cipherMAC->cipher(padded, result, *symkey, *selectedIV, false);
                          return result;
                      });
}

ByteVector CMACCrypto::shift_string(const ByteVector &buf, unsigned char xorparam)
{
    ByteVector ret = buf;

    for (unsigned int i = 0; i < ret.size() - 1; ++i)
    {
        ret[i] = ret[i] << 1;
        // add the carry over bit
        ret[i] = ret[i] | ((ret[i + 1] & 0x80) ? 0x01 : 0x00);
    }

    ret[ret.size() - 1] = ret[ret.size() - 1] << 1;

    if (xorparam != 0x00)
    {
        ret[ret.size() - 1] = static_cast<unsigned char>(ret[ret.size() - 1] ^ xorparam);
    }

    return ret;
}
}
}
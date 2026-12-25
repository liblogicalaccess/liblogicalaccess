/**
 * \file samav2commands.hpp
 * \author Adrien J. <adrien.jund@islog.com>
 * \brief SAMAV2Commands commands.
 */

#ifndef LOGICALACCESS_SAMAV2COMMANDS_HPP
#define LOGICALACCESS_SAMAV2COMMANDS_HPP

#include <logicalaccess/plugins/cards/samav/samtypes.hpp>
#include <logicalaccess/plugins/cards/samav/samcommands.hpp>
#include <openssl/rsa.h>
#include <mutex>

namespace logicalaccess
{

// todo: We removed export macro to fix link issue. need to investigate more.
/**
 * \brief The commands added by the SAM AV2. They are also available on the SAM AV3.
 * RSA keys are in the PKI key entries of the SAM: 0 and 1 can have a private key, 2 only has a
 * public key. The hash algorithms are the values of sam::HashAlgo.
 */
template <typename T, typename S>
class SAMAV2Commands : public ICommands
{
  public:
    /**
     * \brief To lock from activateOfflineKey() to the last operation with this key, as the SAM has a
     * single active key.
     */
    std::mutex &offlineCryptoMutex() { return offlineCryptoMutex_; }
    /**
     * \brief Read a key in clear. The settings of the key entry must allow it.
     * \param keyno The key entry.
     * \param keyversion The version of the key.
     * \param divInput The diversification input, empty to get the key itself.
     */
    virtual ByteVector dumpSecretKey(unsigned char keyno, unsigned char keyversion, const ByteVector& divInput) = 0;

    /**
     * \brief Choose the key of the next offline operations, such as encipherOfflineData().
     * \param keyno The key entry.
     * \param keyversion The version of the key.
     * \param divInput The diversification input, empty for none.
     */
    virtual void activateOfflineKey(unsigned char keyno, unsigned char keyversion, const ByteVector& divInput) = 0;

    /**
     * \brief Decrypt with the active key, see activateOfflineKey().
     * \param data The data, 240 bytes at most.
     */
    virtual ByteVector decipherOfflineData(const ByteVector &data) = 0;

    /**
     * \brief Encrypt with the active key, see activateOfflineKey().
     * \param data The data, 240 bytes at most.
     */
    virtual ByteVector encipherOfflineData(const ByteVector &data) = 0;
	
    /**
     * \brief Change a key entry with data that was encrypted in advance, so without knowing the keys.
     * \param keyno The key entry.
     * \param updateSettings What to change in the entry.
     * \param changecnt The change counter used to encrypt the data. It prevents to use it twice.
     * \param encke The encrypted entry, with its MAC.
     */
    virtual void changeKeyEntryOffline(unsigned char keyno, const KeyEntryUpdateSettings& updateSettings,
        unsigned short changecnt, const ByteVector& encke) = 0;
	
    /**
     * \brief Change a key usage counter with data that was encrypted in advance. See
     * changeKeyEntryOffline().
     */
    virtual void changeKUCEntryOffline(unsigned char kucno, const KucEntryUpdateSettings& updateSettings,
        unsigned short changecnt, const ByteVector& enckuc) = 0;
	
    /**
     * \brief Disable a key entry with data that was encrypted in advance. See
     * changeKeyEntryOffline().
     * \param keyno The key entry.
     * \param changecnt The change counter used to encrypt the data.
     * \param encuid The encrypted UID of the SAM, with its MAC.
     */
    virtual void disableKeyEntryOffline(unsigned char keyno, unsigned short changecnt, const ByteVector& encuid) = 0;

    /**
     * \brief Generate an RSA key pair in the SAM.
     * \param keyNo The PKI key entry, 0 or 1.
     * \param configSettings The settings of the entry.
     * \param keyNoCEK The key entry that is needed to change this one.
     * \param keyNoVCEK The version of this key.
     * \param keyNoRef The key usage counter of the entry.
     * \param accessKeys The key needed to use the entry, if includeAccess is true.
     * \param nLen The length of the modulus, 64 to 256 bytes, multiple of 8.
     * \param eLen The length of the exponent, 4 to 256 bytes, multiple of 4.
     * \param pki_e The public exponent, of eLen bytes. Empty to let the SAM choose it.
     * \param includeAccess Whether accessKeys is sent.
     */
    virtual void PKI_GenerateKeyPair(unsigned char keyNo, const sam::pki::PKISet &configSettings, unsigned char keyNoCEK,
            unsigned char keyNoVCEK, unsigned char keyNoRef, const sam::AEKVAEK &accessKeys,
            unsigned short nLen = 0x40, unsigned short eLen = 0x04, const ByteVector &pki_e = {},
            bool includeAccess = false) = 0;

    /**
     * \brief Write an RSA key in the SAM. The numbers are big endian.
     * \param keyNo The PKI key entry: 0 or 1, or 2 for a public key only.
     * \param configSettings The settings of the entry.
     * \param keyNoCEK The key entry that is needed to change this one.
     * \param keyNoVCEK The version of this key.
     * \param refNoKUC The key usage counter of the entry.
     * \param pki_n The modulus, 64 to 256 bytes.
     * \param pki_e The public exponent, 4 to 256 bytes.
     * \param pki_p The first prime. As for the parts that follow, it is empty for a public key.
     * \param pki_q The second prime.
     * \param pki_dP The first exponent.
     * \param pki_dQ The second exponent.
     * \param pki_ipq The coefficient.
     * \param accessKeys The key needed to use the entry, if includeAccess is true.
     * \param includeAccess Whether accessKeys is sent.
     * \param updateSettingsOnly Only change the settings, and keep the key.
     */
    virtual void PKI_ImportKey(unsigned char keyNo, const sam::pki::PKISet &configSettings,
                      unsigned char keyNoCEK, unsigned char keyNoVCEK,
                      unsigned char refNoKUC, const ByteVector &pki_n,
                      const ByteVector &pki_e, const ByteVector &pki_p = {},
                      const ByteVector &pki_q = {}, const ByteVector &pki_dP = {},
                      const ByteVector &pki_dQ = {}, const ByteVector &pki_ipq = {},
                      const sam::AEKVAEK &accessKeys = {}, bool includeAccess = false,
                      bool updateSettingsOnly = false) = 0;

    /**
     * \brief Read an RSA private key in clear. The settings of the entry must allow it.
     * \param keyNo The PKI key entry, 0 or 1.
     * \param returnAEK Whether to also get the key needed to use the entry.
     */
    virtual sam::pki::ExportedPrivateKey PKI_ExportPrivateKey(unsigned char keyNo, bool returnAEK = false) = 0;

    /**
     * \brief Read an RSA public key.
     * \param keyNo The PKI key entry.
     * \param returnAEK Whether to also get the key needed to use the entry.
     */
    virtual sam::pki::ExportedPublicKey PKI_ExportPublicKey(unsigned char keyNo, bool returnAEK = false) = 0;

    /**
     * \brief Change up to 3 key entries, encrypted and signed by this computer with RSA keys.
     * \param encPublicKeyDer The public key of the entry keyNoEnc, in DER.
     * \param signPrivateKeyDer The private key that matches the entry keyNoSign, in DER.
     * \param keyNoEnc The PKI key entry that decrypts the data.
     * \param keyNoSign The PKI key entry that checks the signature.
     * \param requestAck Whether the SAM returns an acknowledgment.
     * \param keyNoAck The PKI key entry that signs the acknowledgment.
     * \param hashAlgo The hash algorithm.
     * \param updates The new key entries.
     * \param changeCounter The change counter, that prevents to use the same data twice.
     * \return The acknowledgment, or an empty buffer if it was not requested.
     */
    virtual ByteVector PKI_UpdateKeyEntries(const ByteVector &encPublicKeyDer, const ByteVector &signPrivateKeyDer,
                         unsigned char keyNoEnc, unsigned char keyNoSign, bool requestAck,
                         unsigned char keyNoAck, unsigned char hashAlgo,
                         const std::vector<sam::SAMKeyEntryUpdate> &updates,
                         uint16_t changeCounter) = 0;

    /**
     * \brief Change up to 3 key entries, with data that is already encrypted and signed, for example by
     * PKI_EncipherKeyEntries().
     * \param nbKeyEntries The number of key entries in the data.
     * \param encKeyFrame The encrypted key entries.
     * \param signature The signature of the data.
     * \param keyNoEnc,keyNoSign,requestAck,keyNoAck,hashAlgo See the first overload.
     */
    virtual ByteVector PKI_UpdateKeyEntries(unsigned char keyNoEnc, unsigned char keyNoSign,
                             bool requestAck, unsigned char keyNoAck,
                             unsigned char hashAlgo, unsigned char nbKeyEntries,
                             const ByteVector &encKeyFrame, const ByteVector &signature) = 0;

    /**
     * \brief Encrypt and sign up to 3 key entries of this SAM, to write them in another one with
     * PKI_UpdateKeyEntries().
     * \param hashAlgo The hash algorithm.
     * \param keyNoEnc The PKI key entry that encrypts the data.
     * \param keyNoSign The PKI key entry that signs the data.
     * \param keyNoDec The PKI key entry of the other SAM that decrypts the data.
     * \param keyNoVerif The PKI key entry of the other SAM that checks the signature.
     * \param persoCtr The change counter for the other SAM.
     * \param keyEntries The key entries: the number in this SAM, and the one in the other SAM.
     * \param divInput The diversification input, 31 bytes at most, empty for none.
     */
    virtual ByteVector PKI_EncipherKeyEntries(unsigned char hashAlgo, unsigned char keyNoEnc,
            unsigned char keyNoSign, unsigned char keyNoDec, unsigned char keyNoVerif,
            unsigned short persoCtr, const std::vector<std::pair<unsigned char, unsigned char>> &keyEntries,
            const ByteVector &divInput = {}) = 0;

    /**
     * \brief Compute a hash with the SAM.
     */
    virtual ByteVector PKI_GenerateHash(unsigned char hashAlgo, const ByteVector &message) = 0;

    /**
     * \brief Sign a hash with an RSA key. The signature is then returned by PKI_SendSignature().
     * \param hashAlgo The algorithm that was used to compute the hash.
     * \param keyNoSign The PKI key entry, 0 or 1.
     * \param hash The hash, not the message.
     */
    virtual void PKI_GenerateSignature(unsigned char hashAlgo, unsigned char keyNoSign, const ByteVector &hash) = 0;

    /**
     * \brief Get the signature made by PKI_GenerateSignature().
     */
    virtual ByteVector PKI_SendSignature() = 0;

    /**
     * \brief Check an RSA signature.
     * \param hashAlgo The algorithm that was used to compute the hash.
     * \param keyNoVerif The PKI key entry.
     * \param hash The hash, not the message.
     * \param signature The signature.
     * \throw LibLogicalAccessException if the signature is not valid.
     */
    virtual void PKI_VerifySignature(unsigned char hashAlgo, unsigned char keyNoVerif,
                                         const ByteVector &hash,
                                         const ByteVector &signature) = 0;

    /**
     * \brief Encrypt a short data with an RSA public key.
     * \param hashAlgo The hash algorithm of the padding.
     * \param keyNoEnc The PKI key entry.
     * \param plainData The data.
     */
    virtual ByteVector PKI_EncipherData(unsigned char hashAlgo,
                                            unsigned char keyNoEnc,
                                            const ByteVector &plainData) = 0;

    /**
     * \brief Decrypt data with an RSA private key. See PKI_EncipherData().
     * \param hashAlgo The hash algorithm of the padding.
     * \param keyNoDec The PKI key entry, 0 or 1.
     * \param encData The encrypted data.
     */
    virtual ByteVector PKI_DecipherData(unsigned char hashAlgo,
                                            unsigned char keyNoDec,
                                            const ByteVector &encData) = 0;

  private:
    std::mutex offlineCryptoMutex_;
};
}

#endif /* LOGICALACCESS_SAMAV2COMMANDS_HPP */
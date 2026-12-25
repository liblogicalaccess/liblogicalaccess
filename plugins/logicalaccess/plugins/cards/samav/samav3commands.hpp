/**
 * \file samav3commands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief SAMAV3Commands commands.
 */

#ifndef LOGICALACCESS_SAMAV3COMMANDS_HPP
#define LOGICALACCESS_SAMAV3COMMANDS_HPP

#include <logicalaccess/plugins/cards/samav/samcommands.hpp>

namespace logicalaccess
{
/**
 * \brief The commands added by the SAM AV3: export of key entries, ECC, and EMV.
 * In the EMV commands, rid is the identifier of the payment scheme (5 bytes), pkId is the index of
 * its public key, and pkExpLen is the length of a public exponent: 1 for 3, 3 for 65537.
 */
template <typename T, typename S>
class SAMAV3Commands : public ICommands
{
  public:
    /**
     * \brief Encrypt a key entry of this SAM, to write it in another one with
     * SAMAV2Commands::changeKeyEntryOffline().
     * \param keyno The key entry of this SAM.
     * \param targetKeyno The key entry of the other SAM.
     * \param changeCounter The change counter for the other SAM.
     * \param channel The logical channel, 0 to 3.
     * \param targetSamUid The UID of the other SAM, empty for any of them.
     * \param divInput The diversification input, empty for none.
     */
    virtual ByteVector encipherKeyEntry(unsigned char keyno,
                                  unsigned char targetKeyno,
                                  unsigned short changeCounter,
                                  unsigned char channel = 0,
                                  const ByteVector& targetSamUid = ByteVector(),
                                  const ByteVector& divInput = ByteVector()) = 0;

    /**
     * \brief Write an ECC public key in the SAM.
     * \param keyNo The ECC key entry, 0 to 7.
     * \param eccSet The settings of the entry.
     * \param keyNoCEK The key entry that is needed to change this one.
     * \param keyNoVCEK The version of this key.
     * \param keyNoKUC The key usage counter of the entry.
     * \param keyNoAEK The key entry that is needed to use this one.
     * \param keyNoVAEK The version of this key.
     * \param eccPublicKey The uncompressed point: 0x04, X and Y. 65 bytes at most.
     * \param settingsOnly Only change the settings, and keep the key.
     */
    virtual void PKI_ImportEccKey(unsigned char keyNo, unsigned short eccSet,
                                  unsigned char keyNoCEK, unsigned char keyNoVCEK,
                                  unsigned char keyNoKUC, unsigned char keyNoAEK,
                                  unsigned char keyNoVAEK,
                                  const ByteVector &eccPublicKey = ByteVector(),
                                  bool settingsOnly              = false) = 0;

    /**
     * \brief Write the parameters of an ECC curve in the SAM.
     * \param curveNo The curve entry, 0 to 3.
     * \param keyNoCCK The key entry that is needed to change this one.
     * \param keyNoVCCK The version of this key.
     * \param eccCurve The size of the field and the size of the order (1 byte each), then the prime, A,
     * B, the X and Y coordinates of the base point, and the order.
     * \param settingsOnly Only change the settings, and keep the curve.
     */
    virtual void PKI_ImportEccCurve(unsigned char curveNo, unsigned char keyNoCCK,
                                    unsigned char keyNoVCCK,
                                    const ByteVector &eccCurve = ByteVector(),
                                    bool settingsOnly          = false) = 0;

    /**
     * \brief Read an ECC key entry.
     * \param keyNo The ECC key entry, 0 to 7.
     * \return The answer of the SAM: the settings and the public key.
     */
    virtual ByteVector PKI_ExportEccPublicKey(unsigned char keyNo) = 0;

    /**
     * \brief Check an ECC signature.
     * \param keyNo The ECC key entry, 0 to 7.
     * \param curveNo The curve entry, 0 to 3.
     * \param message The data that was signed, 255 bytes at most.
     * \param signature The signature.
     * \throw LibLogicalAccessException if the signature is not valid.
     */
    virtual void PKI_VerifyEccSignature(unsigned char keyNo, unsigned char curveNo,
                                        const ByteVector &message,
                                        const ByteVector &signature) = 0;

    /**
     * \brief Write the public key of a payment scheme in the SAM.
     * \param rid The payment scheme.
     * \param pkId The index of the public key.
     * \param set The settings of the entry.
     * \param keyNoCEK The key entry that is needed to change this one.
     * \param keyVCEK The version of this key.
     * \param keyNoAEK The key entry that is needed to use this one.
     * \param keyVAEK The version of this key.
     * \param pkExpLen The length of the public exponent: 1 for 3, 3 for 65537.
     * \param pk The modulus, 64 to 248 bytes.
     * \param checkSum The checksum of the key, 20 bytes.
     * \param settingsOnly Only change the settings. The key and the checksum must then be empty.
     */
    virtual void PKI_ImportCaPk(const ByteVector &rid, unsigned char pkId,
                                      unsigned short set, unsigned char keyNoCEK,
                                      unsigned char keyVCEK, unsigned char keyNoAEK,
                                      unsigned char keyVAEK, unsigned char pkExpLen,
                                      const ByteVector &pk       = ByteVector(),
                                      const ByteVector &checkSum = ByteVector(),
                                      bool settingsOnly          = false) = 0;

    /**
     * \brief Same as PKI_ImportCaPk(), with data that was encrypted in advance.
     * \param offlineCryptogram The change counter, the encrypted data and its MAC.
     * \param settingsOnly Only change the settings.
     * \param expectResponseData Whether the SAM returns an acknowledgment.
     * \return The acknowledgment, 8 bytes, or an empty buffer if it was not requested.
     */
    virtual ByteVector PKI_ImportCaPkOffline(const ByteVector &offlineCryptogram,
                                     bool settingsOnly, bool expectResponseData) = 0;

    /**
     * \brief Remove the public key of a payment scheme.
     */
    virtual void PKI_RemoveCaPk(const ByteVector &rid, unsigned char pkId) = 0;

    /**
     * \brief Same as PKI_RemoveCaPk(), with data that was encrypted in advance.
     * \param changeCounter The change counter used to encrypt the data.
     * \param encCaPkRef The encrypted reference of the key.
     * \param offlineMac The MAC. The three first parameters must have 26 bytes in total.
     * \param expectResponseData Whether the SAM returns an acknowledgment.
     * \return The acknowledgment, 8 bytes, or an empty buffer if it was not requested.
     */
    virtual ByteVector PKI_RemoveCaPkOffline(unsigned short changeCounter, const ByteVector &encCaPkRef,
                                             const ByteVector &offlineMac, bool expectResponseData) = 0;

    /**
     * \brief Read the public key of a payment scheme.
     * \param rid The payment scheme.
     * \param pkId The index of the public key.
     * \param settingsOnly Only read the settings.
     * \return The answer of the SAM, not decoded.
     */
    virtual ByteVector PKI_ExportCaPk(const ByteVector &rid, unsigned char pkId, bool settingsOnly) = 0;

    /**
     * \brief Check the certificate of a card issuer, and load its public key for PKI_LoadIccPk().
     * \param rid The payment scheme.
     * \param pkId The index of its public key.
     * \param issuerPkCert The certificate, 255 bytes at most.
     * \param issuerPkRemainder The end of the modulus, if it is not in the certificate.
     * \param pkExpLen The length of the public exponent: 1 for 3, 3 for 65537.
     * \return The answer of the SAM, 9 bytes, not decoded.
     */
    virtual ByteVector PKI_LoadIssuerPk(const ByteVector &rid, unsigned char pkId,
                                        const ByteVector &issuerPkCert,
                                        const ByteVector &issuerPkRemainder,
                                        unsigned char pkExpLen) = 0;

    /**
     * \brief Check the certificate of a card, and load its public key. PKI_LoadIssuerPk() has to be
     * called before.
     * \param iccPkCert The certificate, 255 bytes at most.
     * \param iccPkRemainder The end of the modulus, if it is not in the certificate.
     * \param staticData The static data to authenticate.
     * \param pkExpLen The length of the public exponent: 1 for 3, 3 for 65537.
     * \return The answer of the SAM, 16 bytes, not decoded.
     */
    virtual ByteVector PKI_LoadIccPk(const ByteVector &iccPkCert,
                                     const ByteVector &iccPkRemainder,
                                     const ByteVector &staticData, unsigned char pkExpLen) = 0;

    /**
     * \brief Decrypt the signed static application data of a payment card, with the key of its issuer.
     * \param ssad The signed data, at least 64 bytes.
     * \return The answer of the SAM, 23 bytes, not decoded.
     */
    virtual ByteVector SAM_RecoverStaticData(const ByteVector &ssad) = 0;

    /**
     * \brief Decrypt the signed dynamic application data of a payment card, with the key of the card.
     * \param sdad The signed data, at least 64 bytes.
     */
    virtual ByteVector SAM_RecoverDynamicData(const ByteVector &sdad) = 0;

    /**
     * \brief Encrypt a PIN with the key of a payment card.
     * \param pinBlock The PIN block, 8 bytes.
     * \param iccNumber The unpredictable number given by the card, 8 bytes.
     */
    virtual ByteVector SAM_EncipherPIN(const ByteVector &pinBlock, const ByteVector &iccNumber) = 0;
};
}

#endif /* LOGICALACCESS_SAMAV3COMMANDS_HPP */
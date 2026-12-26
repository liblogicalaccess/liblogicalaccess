/**
 * \file ntagxdnacommands.hpp
 * \brief Commands of the NTAG X DNA only.
 */

#ifndef LOGICALACCESS_NTAGXDNACOMMANDS_HPP
#define LOGICALACCESS_NTAGXDNACOMMANDS_HPP

#include <logicalaccess/cards/icommands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/duox/duoxcommands.hpp>
#include <logicalaccess/plugins/cards/ntagdna/sigmai.hpp>

namespace logicalaccess
{
/** \brief What a private key can do, to combine. */
constexpr std::uint16_t NTAGXDNA_KEY_SIGMA_I = 1 << 2; /**< Authenticate with SIGMA-I. */
constexpr std::uint16_t NTAGXDNA_KEY_SIGN    = 1 << 4; /**< Sign data. */
constexpr std::uint16_t NTAGXDNA_KEY_SDM     = 1 << 5; /**< Sign the URL of a NDEF file. */

class LLA_CARDS_DESFIRE_API NTAGXDNACommands : public ICommands
{
  public:
    /**
     * \brief Authenticate with certificates, in both directions.
     *
     * The secure messaging is then the same as after authenticate(). The access rights are the
     * ones that the card gives to the root certificate of the reader.
     * \return The certificate of the card (X.509, DER).
     */
    virtual ByteVector authenticateSigmaI(const SigmaIParameters &parameters) = 0;

    /**
     * \brief Create, import or change the settings of a private key.
     * \param keyno The number of the private key.
     * \param option What to do.
     * \param curve The curve of the key.
     * \param policy What the key can do, such as NTAGXDNA_KEY_SDM.
     * \param writeAccess Who can change it: the communication mode in bits 5-4, the access
     * condition in bits 3-0.
     * \param usageLimit How many times it can be used, 0 for no limit.
     * \param privateKey 32 bytes, to import it only.
     * \return The public key (04h, x then y) if the card created the key, or nothing.
     */
    virtual ByteVector manageKeyPair(unsigned char keyno, DUOXManageKeyPairOption option,
                                     CurveID curve, std::uint16_t policy,
                                     unsigned char writeAccess, std::uint32_t usageLimit = 0,
                                     const ByteVector &privateKey = ByteVector()) = 0;

    /**
     * \brief Set the public key of a root certificate, for the readers to trust.
     * \param keyno The number of the root key.
     * \param curve The curve of the key.
     * \param accessRights The access conditions given to the readers, one bit each.
     * \param writeAccess Who can change it, as for manageKeyPair().
     * \param publicKey The public key: 04h, x then y.
     * \param issuer The name of the issuer (DER) that the certificates must have, empty for any.
     */
    virtual void manageCARootKey(unsigned char keyno, CurveID curve,
                                 std::uint16_t accessRights, unsigned char writeAccess,
                                 const ByteVector &publicKey,
                                 const ByteVector &issuer = ByteVector()) = 0;

    /**
     * \brief Create a file that holds a counter.
     */
    virtual void createCounterFile(unsigned char fileno, EncryptionMode comSettings,
                                   const DESFireAccessRights &accessRights,
                                   std::uint32_t value) = 0;

    /**
     * \param mode The communication mode of the file.
     */
    virtual std::uint32_t getCounter(unsigned char fileno, EncryptionMode mode) = 0;

    /**
     * \param mode The communication mode of the file.
     */
    virtual void incrementCounter(unsigned char fileno, std::uint32_t value,
                                  EncryptionMode mode) = 0;
};
}

#endif /* LOGICALACCESS_NTAGXDNACOMMANDS_HPP */

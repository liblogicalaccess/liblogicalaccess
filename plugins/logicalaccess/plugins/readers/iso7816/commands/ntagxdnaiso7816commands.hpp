/**
 * \file ntagxdnaiso7816commands.hpp
 * \brief Commands of the NTAG X DNA.
 */

#ifndef LOGICALACCESS_NTAGXDNAISO7816COMMANDS_HPP
#define LOGICALACCESS_NTAGXDNAISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/ntagdna/ntagxdnachip.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/ntagdnaiso7816commands.hpp>

namespace logicalaccess
{
#define CMD_NTAGXDNAISO7816 "NTAGXDNAISO7816"

class LLA_READERS_ISO7816_API NTAGXDNAISO7816Commands : public NTAGDNAISO7816Commands
#ifndef SWIG
    ,
                                                        public NTAGXDNACommands
#endif
{
  public:
    NTAGXDNAISO7816Commands();

    void changeKey(unsigned char keyno, std::shared_ptr<DESFireKey> newkey) override;

    /**
     * \brief Not supported: this card counts the authentications in a file.
     */
    void setFailedAuthenticationLimit(bool enabled, std::uint16_t limit,
                                      std::uint16_t decrement) override;

    /**
     * \brief Not supported by this card.
     */
    void setStrongBackModulation(bool strong) override;

    /**
     * \brief Not supported: the certificate that authenticateSigmaI() verifies proves the origin
     * of this card.
     */
    bool performECCOriginalityCheck() override;

    ByteVector authenticateSigmaI(const SigmaIParameters &parameters) override;

    ByteVector manageKeyPair(unsigned char keyno, DUOXManageKeyPairOption option,
                             CurveID curve, std::uint16_t policy, unsigned char writeAccess,
                             std::uint32_t usageLimit     = 0,
                             const ByteVector &privateKey = ByteVector()) override;

    void manageCARootKey(unsigned char keyno, CurveID curve, std::uint16_t accessRights,
                         unsigned char writeAccess, const ByteVector &publicKey,
                         const ByteVector &issuer = ByteVector()) override;

    void createCounterFile(unsigned char fileno, EncryptionMode comSettings,
                           const DESFireAccessRights &accessRights, std::uint32_t value) override;

    std::uint32_t getCounter(unsigned char fileno, EncryptionMode mode) override;

    void incrementCounter(unsigned char fileno, std::uint32_t value,
                          EncryptionMode mode) override;

#ifndef SWIG
    std::shared_ptr<Chip> getChip() const override
    {
        return NTAGDNAISO7816Commands::getChip();
    }

    std::shared_ptr<ReaderCardAdapter> getReaderCardAdapter() const override
    {
        return NTAGDNAISO7816Commands::getReaderCardAdapter();
    }
#endif

  private:
    ByteVector sendSigmaIMessage(unsigned char repository, const ByteVector &message);
};
}

#endif /* LOGICALACCESS_NTAGXDNAISO7816COMMANDS_HPP */

#pragma once

#include <logicalaccess/plugins/cards/desfire/desfirekeyauthentication.hpp>

namespace logicalaccess
{

class DESFireISO7816Commands;
class SAMChip;
class SAMKeyStorage;

class DESFireSAMAuthentication : public DESFireKeyAuthentication
{
  public:
    DESFireSAMAuthentication(DESFireISO7816Commands &commands,
                             std::shared_ptr<SAMKeyStorage> storage);

    bool supportsAuthentication(DESFireAuthenticationMode mode) const override;
    DESFireAuthenticationResult authenticate(
        DESFireAuthenticationMode mode, std::uint8_t keyno,
        std::shared_ptr<DESFireKey> key, const ByteVector &diversification,
        const Exchange &exchange, std::shared_ptr<ISO7816Commands> isoCommands,
        const DESFireAuthenticationOptions &options) override;

  private:
    std::shared_ptr<SAMChip> getSAMChip() const;
    void authenticateISO(std::shared_ptr<DESFireKey> key, DESFireISOAlgorithm algorithm,
                         bool isMasterCardKey, std::uint8_t keyno,
                         const ByteVector &diversification,
                         std::shared_ptr<ISO7816Commands> isoCommands);
    void authenticateEV2First(std::uint8_t keyno, std::shared_ptr<DESFireKey> key,
                              const ByteVector &diversification, const Exchange &exchange);
    void authenticateNative(DESFireAuthenticationMode mode, std::uint8_t keyno,
                            std::shared_ptr<DESFireKey> key, const ByteVector &diversification,
                            const Exchange &exchange,
                            std::size_t verificationLength);
    ByteVector authenticateP1(std::shared_ptr<DESFireKey> key, ByteVector rndb,
                             ByteVector diversify, bool evxauth = false,
                             bool authfirst = true, bool suppresssm = false) const;
    void authenticateP2(unsigned char keyno, ByteVector rndap, bool ev2 = false) const;

    DESFireISO7816Commands &commands_;
    std::shared_ptr<SAMKeyStorage> storage_;
};

}

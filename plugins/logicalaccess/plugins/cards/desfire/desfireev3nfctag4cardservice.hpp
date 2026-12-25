/**
 * \file desfireev3nfctag4cardservice.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief DESFire EV3 NFC Tag 4 card service.
 */

#ifndef LOGICALACCESS_DESFIREEV3NFCTAG4CARDSERVICE_HPP
#define LOGICALACCESS_DESFIREEV3NFCTAG4CARDSERVICE_HPP

#include <logicalaccess/plugins/cards/desfire/desfireev1nfctag4cardservice.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>

namespace logicalaccess
{
class DESFireChip;

#define NFC_CARDSERVICE_DESFIREEV3 "DESFireEV3NFCTag4"

/**
 * \brief The DESFire EV3 NFC Tag card service base class.
 */
class LLA_CARDS_DESFIRE_API DESFireEV3NFCTag4CardService
    : public DESFireEV1NFCTag4CardService
{
  public:
    /**
     * \brief Constructor.
     * \param chip The chip.
     */
    explicit DESFireEV3NFCTag4CardService(std::shared_ptr<Chip> chip)
        : DESFireEV1NFCTag4CardService(chip)
    {
    }

    ~DESFireEV3NFCTag4CardService()
    {
    }

    std::string getCSType() override
    {
        return NFC_CARDSERVICE_DESFIREEV3;
    }

    /**
     * \brief Create the NFC application, and write an URI with writeSDMFile().
     */
    void writeSDM(const std::string& baseUri);

    /**
     * \brief Write an URI whose parameters are filled in by the card each time it is read, with Secure
     * Dynamic Messaging.
     * The NFC application must exist. Its key 2 encrypts the UID and the counter, and its key 1
     * computes the MAC.
     * \param baseUri The URI to complete.
     * \param paramVcuid The name of the parameter for the UID in clear. It is only used if paramPicc is
     * empty. As for the other ones, an empty name removes the parameter.
     * \param paramPicc The name of the parameter for the encrypted UID and read counter.
     * \param paramReadCtr The name of the parameter for the read counter in clear, if paramPicc is
     * empty.
     * \param paramMAC The name of the parameter for the MAC.
     * \param isoFIDNDEFFile The ISO file identifier of the NDEF file.
     */
    void writeSDMFile(const std::string& baseUri, 
                  const std::string& paramVcuid = "",
                  const std::string& paramPicc = "picc",
                  const std::string& paramReadCtr = "",
                  const std::string& paramMAC = "mac",
                  unsigned short isoFIDNDEFFile = 0xe104);

  protected:
    std::shared_ptr<DESFireEV3Chip> getDESFireEV3Chip() const
    {
        return std::dynamic_pointer_cast<DESFireEV3Chip>(getChip());
    }

    void createNDEFFile(const DESFireAccessRights& dar, unsigned short isoFIDNDEFFile,
                                unsigned short NDEFFileSize) override;
};
}

#endif /* LOGICALACCESS_DESFIREEV3NFCTAG4CARDSERVICE_HPP */
/**
 * \file ntagdnanfctag4cardservice.hpp
 * \brief NFC Tag type 4 card service of the NTAG DNA.
 */

#ifndef LOGICALACCESS_NTAGDNANFCTAG4CARDSERVICE_HPP
#define LOGICALACCESS_NTAGDNANFCTAG4CARDSERVICE_HPP

#include <logicalaccess/plugins/cards/iso7816/iso7816nfctag4cardservice.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntagdnachip.hpp>

namespace logicalaccess
{
#define NFC_CARDSERVICE_NTAGDNA "NTAGDNANFCTag4"

/**
 * \brief Read and write the NDEF message, and make the tag insert its identifier, its read
 * counter and a MAC in a URL.
 *
 * The NDEF file must be freely writable, as it is in factory.
 */
class LLA_CARDS_DESFIRE_API NTAGDNANFCTag4CardService : public ISO7816NFCTag4CardService
{
  public:
    using ISO7816NFCTag4CardService::readNDEFFile;

    explicit NTAGDNANFCTag4CardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return NFC_CARDSERVICE_NTAGDNA;
    }

    /**
     * \brief Set the key 0, required by writeSDM(). The default one is the one in factory.
     */
    void setApplicationKey(std::shared_ptr<DESFireKey> key)
    {
        d_applicationKey = key;
    }

    std::shared_ptr<NdefMessage> readNDEF() override;

    void writeNDEF(std::shared_ptr<NdefMessage> records) override;

    void eraseNDEF() override;

    /**
     * \brief Write a URL that the tag completes each time that it is read.
     *
     * SecureDynamicMessaging::verifyUri() checks the result, with the keys 2 and 1. Change
     * these keys: with the ones in factory, anybody can produce a valid URL.
     * \param baseUri The URL.
     * \param parameters The names of the parameters that the tag fills.
     * \param writeKey Who can write the NDEF file afterwards. The key 0 by default, so that the
     * URL can't be replaced freely.
     */
    void writeSDM(const std::string &baseUri,
                  const SDMUriParameters &parameters = SDMUriParameters(),
                  TaskAccessRights writeKey          = AR_KEY0);

  protected:
    std::shared_ptr<ISO7816Commands> getISO7816Commands() const override;

  private:
    std::shared_ptr<NTAGDNAChip> getNTAGDNAChip() const;

    void selectApplication() const;

    std::shared_ptr<DESFireKey> d_applicationKey;
};
}

#endif /* LOGICALACCESS_NTAGDNANFCTAG4CARDSERVICE_HPP */

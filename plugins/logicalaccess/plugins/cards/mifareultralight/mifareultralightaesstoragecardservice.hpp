/**
 * \file mifareultralightaesstoragecardservice.hpp
 * \brief Mifare Ultralight AES storage card service.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTAESSTORAGECARDSERVICE_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTAESSTORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaeschip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightstoragecardservice.hpp>

namespace logicalaccess
{
#define STORAGECARDSERVICE_MIFARE_ULTRALIGHTAES "MifareUltralightAESStorage"

/**
 * \brief The storage card service of Mifare Ultralight AES. It authenticates with the key of
 * the access informations, if there is one.
 *
 * Writing access informations changes the data protection key. It doesn't change which pages
 * it protects: see MifareUltralightAESCommands::writeConfiguration.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightAESStorageCardService
    : public MifareUltralightStorageCardService
{
  public:
    explicit MifareUltralightAESStorageCardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return STORAGECARDSERVICE_MIFARE_ULTRALIGHTAES;
    }

  protected:
    void authenticate(std::shared_ptr<AccessInfo> aiToUse) override;

    void changeAccess(std::shared_ptr<AccessInfo> aiToWrite) override;

  private:
    std::shared_ptr<MifareUltralightAESCommands> getCardCommands() const;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTAESSTORAGECARDSERVICE_HPP */

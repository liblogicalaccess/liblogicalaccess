/**
 * \file mifareultralightev1storagecardservice.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x storage card service.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1STORAGECARDSERVICE_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1STORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1chip.hpp>

namespace logicalaccess
{
#define STORAGECARDSERVICE_MIFARE_ULTRALIGHTEV1 "MifareUltralightEV1Storage"

/**
 * \brief The storage card service of Mifare Ultralight EV1 and NTAG21x. It sends the
 * password of the access informations, if there is one.
 *
 * Writing access informations changes the password and the PACK. It doesn't change which
 * pages they protect (AUTH0 and PROT in the configuration pages).
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightEV1StorageCardService
    : public MifareUltralightStorageCardService
{
  public:
    explicit MifareUltralightEV1StorageCardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return STORAGECARDSERVICE_MIFARE_ULTRALIGHTEV1;
    }

  protected:
    void authenticate(std::shared_ptr<AccessInfo> aiToUse) override;

    void changeAccess(std::shared_ptr<AccessInfo> aiToWrite) override;

    std::shared_ptr<MifareUltralightEV1Chip> getMifareUltralightEV1Chip() const
    {
        return std::dynamic_pointer_cast<MifareUltralightEV1Chip>(getChip());
    }
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTEV1STORAGECARDSERVICE_HPP */

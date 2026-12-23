/**
 * \file mifareultralightcstoragecardservice.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight C storage card service.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTCSTORAGECARDSERVICE_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTCSTORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightccommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcchip.hpp>

namespace logicalaccess
{
#define STORAGECARDSERVICE_MIFARE_ULTRALIGHTC "MifareUltralightCStorage"

/**
 * \brief The Mifare Ultralight C storage card service base class.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightCStorageCardService
    : public MifareUltralightStorageCardService
{
  public:
    /**
     * \brief Constructor.
     * \param chip The chip.
     */
    explicit MifareUltralightCStorageCardService(std::shared_ptr<Chip> chip);

    /**
     * \brief Destructor.
     */
    ~MifareUltralightCStorageCardService();

    std::string getCSType() override
    {
        return STORAGECARDSERVICE_MIFARE_ULTRALIGHTC;
    }

  protected:
    void authenticate(std::shared_ptr<AccessInfo> aiToUse) override;

    void changeAccess(std::shared_ptr<AccessInfo> aiToWrite) override;

    /*
     * \brief Get the associated Mifare Ultralight C chip.
     * \return The Mifare Ultralight C chip.
     */
    std::shared_ptr<MifareUltralightCChip> getMifareUltralightCChip() const
    {
        return std::dynamic_pointer_cast<MifareUltralightCChip>(
            getMifareUltralightChip());
    }
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTCSTORAGECARDSERVICE_HPP */
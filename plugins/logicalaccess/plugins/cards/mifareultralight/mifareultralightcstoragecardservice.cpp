/**
 * \file mifareultralightcstoragecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight C storage card service.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcchip.hpp>

namespace logicalaccess
{
MifareUltralightCStorageCardService::MifareUltralightCStorageCardService(
    std::shared_ptr<Chip> chip)
    : MifareUltralightStorageCardService(chip)
{
}

MifareUltralightCStorageCardService::~MifareUltralightCStorageCardService()
{
}

void MifareUltralightCStorageCardService::authenticate(
    std::shared_ptr<AccessInfo> aiToUse)
{
    getMifareUltralightCChip()->getMifareUltralightCCommands()->authenticate(aiToUse);
}

void MifareUltralightCStorageCardService::changeAccess(
    std::shared_ptr<AccessInfo> aiToWrite)
{
    getMifareUltralightCChip()->getMifareUltralightCCommands()->changeKey(aiToWrite);
}
}

#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaeschip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1chip.hpp>

extern "C" {
LLA_CARDS_MIFAREULTRALIGHT_API char *getLibraryName()
{
    return (char *)"MifareUltralight";
}

LLA_CARDS_MIFAREULTRALIGHT_API void
getMifareUltralightCChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifareUltralightCChip>();
    }
}

LLA_CARDS_MIFAREULTRALIGHT_API void
getMifareUltralightChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifareUltralightChip>();
    }
}

LLA_CARDS_MIFAREULTRALIGHT_API void
getMifareUltralightEV1Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifareUltralightEV1Chip>();
    }
}

LLA_CARDS_MIFAREULTRALIGHT_API void
getNTAG21xChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::NTAG21xChip>();
    }
}

LLA_CARDS_MIFAREULTRALIGHT_API void
getMifareUltralightAESChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifareUltralightAESChip>();
    }
}

LLA_CARDS_MIFAREULTRALIGHT_API bool getChipInfoAt(unsigned int index, char *chipname,
                                                  size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_MIFAREULTRALIGHT, &getMifareUltralightChip},
        {CHIP_MIFAREULTRALIGHTC, &getMifareUltralightCChip},
        {CHIP_MIFAREULTRALIGHTEV1, &getMifareUltralightEV1Chip},
        {CHIP_NTAG21X, &getNTAG21xChip},
        {CHIP_MIFAREULTRALIGHTAES, &getMifareUltralightAESChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
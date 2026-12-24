#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/samav/samav1chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav3chip.hpp>

extern "C" {
LLA_CARDS_SAMAV_API char *getLibraryName()
{
    return (char *)"SAM";
}

LLA_CARDS_SAMAV_API void getSAM_AV1Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::SAMAV1Chip>();
    }
}

LLA_CARDS_SAMAV_API void getSAM_AV2Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::SAMAV2Chip>();
    }
}

LLA_CARDS_SAMAV_API void getSAM_AV3Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::SAMAV3Chip>();
    }
}

LLA_CARDS_SAMAV_API bool getChipInfoAt(unsigned int index, char *chipname,
                                        size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_SAMAV1, &getSAM_AV1Chip},
        {CHIP_SAMAV2, &getSAM_AV2Chip},
        {CHIP_SAMAV3, &getSAM_AV3Chip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
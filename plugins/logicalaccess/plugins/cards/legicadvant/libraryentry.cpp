#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/legicadvant/legicadvantchip.hpp>

extern "C" {
LLA_CARDS_LEGICADVANT_API char *getLibraryName()
{
    return (char *)"LegicAdvant";
}

LLA_CARDS_LEGICADVANT_API void
getLegicAdvantChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::LegicAdvantChip>();
    }
}

LLA_CARDS_LEGICADVANT_API bool getChipInfoAt(unsigned int index, char *chipname,
                                            size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_LEGICADVANT, &getLegicAdvantChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}

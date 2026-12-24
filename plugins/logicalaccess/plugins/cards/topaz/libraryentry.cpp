#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>

extern "C" {
LLA_CARDS_TOPAZ_API char *getLibraryName()
{
    return (char *)"Topaz";
}

LLA_CARDS_TOPAZ_API void getTopazChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::TopazChip>();
    }
}

LLA_CARDS_TOPAZ_API bool getChipInfoAt(unsigned int index, char *chipname,
                                       size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_TOPAZ, &getTopazChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
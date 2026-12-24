#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816chip.hpp>

extern "C" {
LLA_CARDS_ISO7816_API char *getLibraryName()
{
    return (char *)"ISO7816";
}

LLA_CARDS_ISO7816_API void getISO7816Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::ISO7816Chip>();
    }
}

LLA_CARDS_ISO7816_API bool getChipInfoAt(unsigned int index, char *chipname,
                                         size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_ISO7816, &getISO7816Chip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
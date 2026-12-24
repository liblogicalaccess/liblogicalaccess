#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/plugins/cards/epass/epasschip.hpp>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/readerproviders/readerunit.hpp>
#include <logicalaccess/plugins/cards/epass/lla_cards_epass_api.hpp>

extern "C" {
LLA_CARDS_EPASS_API char *getLibraryName()
{
    return (char *)"Epass";
}

LLA_CARDS_EPASS_API void getEPassChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::EPassChip>();
    }
}

LLA_CARDS_EPASS_API bool getChipInfoAt(unsigned int index, char *chipname,
                                       size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_EPASS, &getEPassChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}

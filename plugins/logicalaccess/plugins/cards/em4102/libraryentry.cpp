#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/em4102/em4102chip.hpp>
#include <logicalaccess/plugins/cards/em4102/lla_cards_em4102_api.hpp>

extern "C" {
LLA_CARDS_EM4102_API char *getLibraryName()
{
    return (char *)"EM4102";
}

LLA_CARDS_EM4102_API void getEM4102Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::EM4102Chip>();
    }
}

LLA_CARDS_EM4102_API bool getChipInfoAt(unsigned int index, char *chipname,
                                        size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_EM4102, &getEM4102Chip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
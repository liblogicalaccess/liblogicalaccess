#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/felica/felicachip.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>
#include <logicalaccess/plugins/cards/felica/lla_cards_felica_api.hpp>

extern "C" {
LLA_CARDS_FELICA_API char *getLibraryName()
{
    return (char *)"FeliCa";
}

LLA_CARDS_FELICA_API void getFeliCaChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::FeliCaChip>();
    }
}

LLA_CARDS_FELICA_API void getFeliCaLiteChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::FeliCaLiteChip>();
    }
}

LLA_CARDS_FELICA_API void getFeliCaLiteSChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::FeliCaLiteSChip>();
    }
}

LLA_CARDS_FELICA_API bool getChipInfoAt(unsigned int index, char *chipname,
                                        size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_FELICA, &getFeliCaChip},
        {CHIP_FELICALITE, &getFeliCaLiteChip},
        {CHIP_FELICALITES, &getFeliCaLiteSChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}

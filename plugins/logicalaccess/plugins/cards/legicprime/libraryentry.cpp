#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimechip.hpp>

extern "C" {
LLA_CARDS_LEGICPRIME_API char *getLibraryName()
{
    return (char *)"LegicPrime";
}

LLA_CARDS_LEGICPRIME_API void
getLegicPrimeChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::LegicPrimeChip>();
    }
}

LLA_CARDS_LEGICPRIME_API bool getChipInfoAt(unsigned int index, char *chipname,
                                            size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_LEGICPRIME, &getLegicPrimeChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
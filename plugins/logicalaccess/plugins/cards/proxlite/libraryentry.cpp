#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/proxlite/proxlitechip.hpp>

extern "C" {
LLA_CARDS_PROXLITE_API char *getLibraryName()
{
    return (char *)"ProxLite";
}

LLA_CARDS_PROXLITE_API void getProxLiteChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::ProxLiteChip>();
    }
}

LLA_CARDS_PROXLITE_API bool getChipInfoAt(unsigned int index, char *chipname,
                                          size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_PROXLITE, &getProxLiteChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
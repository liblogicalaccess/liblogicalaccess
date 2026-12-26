#include <memory>

#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsochip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>

extern "C" {
LLA_CARDS_CALYPSO_API char *getLibraryName()
{
    return (char *)"Calypso";
}

LLA_CARDS_CALYPSO_API void getCalypsoChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
        *chip = std::make_shared<logicalaccess::CalypsoChip>();
}

LLA_CARDS_CALYPSO_API void getCalypsoSAMChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
        *chip = std::make_shared<logicalaccess::CalypsoSAMChip>();
}

LLA_CARDS_CALYPSO_API bool getChipInfoAt(unsigned int index, char *chipname,
                                         size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_CALYPSO, &getCalypsoChip}, {CHIP_CALYPSOSAM, &getCalypsoSAMChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen,
                                                getterfct);
}
}

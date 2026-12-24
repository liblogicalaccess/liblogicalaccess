#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/smartframe/smartframechip.hpp>

extern "C" {
LLA_CARDS_SMARTFRAME_API char *getLibraryName()
{
    return (char *)"SmartFrame";
}

LLA_CARDS_SMARTFRAME_API void
getSmartFrameChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::SmartFrameChip>();
    }
}

LLA_CARDS_SMARTFRAME_API bool getChipInfoAt(unsigned int index, char *chipname,
                                            size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_SMARTFRAME, &getSmartFrameChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
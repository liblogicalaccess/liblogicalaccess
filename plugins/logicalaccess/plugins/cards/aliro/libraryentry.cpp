#include <memory>

#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/plugins/cards/aliro/alirochip.hpp>

extern "C" {
LLA_CARDS_ALIRO_API char *getLibraryName()
{
    return (char *)"Aliro";
}

LLA_CARDS_ALIRO_API void getAliroChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
        *chip = std::make_shared<logicalaccess::AliroChip>();
}

LLA_CARDS_ALIRO_API bool getChipInfoAt(unsigned int index, char *chipname, size_t chipnamelen,
                                       void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_ALIRO, &getAliroChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen,
                                                getterfct);
}
}

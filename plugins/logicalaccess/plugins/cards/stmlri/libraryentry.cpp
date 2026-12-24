#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/stmlri/st25chip.hpp>
#include <logicalaccess/plugins/cards/stmlri/stmlri512chip.hpp>

extern "C" {
LLA_CARDS_STMLRI_API char *getLibraryName()
{
    return (char *)"StmLri512";
}

LLA_CARDS_STMLRI_API void getStmLri512Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::StmLri512Chip>();
    }
}

LLA_CARDS_STMLRI_API void getST25Chip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::ST25Chip>();
    }
}

LLA_CARDS_STMLRI_API bool getChipInfoAt(unsigned int index, char *chipname,
                                        size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_STMLRI512, &getStmLri512Chip},
        {CHIP_ST25, &getST25Chip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}

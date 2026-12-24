#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/generictag/generictagchip.hpp>
#include <logicalaccess/plugins/cards/generictag/lla_cards_generictag_api.hpp>

extern "C" {
LLA_CARDS_GENERICTAG_API char *getLibraryName()
{
    return (char *)CHIP_GENERICTAG;
}

LLA_CARDS_GENERICTAG_API void
getGenericTagChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::GenericTagChip>();
    }
}

LLA_CARDS_GENERICTAG_API void
getGENERIC_T_CLChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::GenericTagChip>("GENERIC_T_CL");
    }
}

LLA_CARDS_GENERICTAG_API void
getGENERIC_T_CL_AChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::GenericTagChip>("GENERIC_T_CL_A");
    }
}

LLA_CARDS_GENERICTAG_API void
setTagIdBitsLengthOfGenericTagChip(std::shared_ptr<logicalaccess::Chip> *chip,
                                   unsigned int bits)
{
    if (chip != nullptr)
    {
        const auto genericTag =
            std::dynamic_pointer_cast<logicalaccess::GenericTagChip>(*chip);
        if (genericTag)
            genericTag->setTagIdBitsLength(bits);
    }
}

LLA_CARDS_GENERICTAG_API bool getChipInfoAt(unsigned int index, char *chipname,
                                            size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {CHIP_GENERICTAG, &getGenericTagChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
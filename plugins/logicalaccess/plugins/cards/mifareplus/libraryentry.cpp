#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL1Chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL0Chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL3Chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplusschip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplusxchip.hpp>

extern "C" {
LLA_CARDS_MIFAREPLUS_API char *getLibraryName()
{
    return (char *)"MifarePlus";
}

LLA_CARDS_MIFAREPLUS_API void
getMifarePlus_SL1_4KChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifarePlusSL1_4kChip>();
    }
}


LLA_CARDS_MIFAREPLUS_API void
getMifarePlus_SL1_2KChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifarePlusSL1_2kChip>();
    }
}


LLA_CARDS_MIFAREPLUS_API void
getMifarePlus_SL0_4KChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifarePlusSL0_4kChip>();
    }
}


LLA_CARDS_MIFAREPLUS_API void
getMifarePlus_SL0_2KChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifarePlusSL0_2kChip>();
    }
}

LLA_CARDS_MIFAREPLUS_API void
getMifarePlus_SL3_4KChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::static_pointer_cast<logicalaccess::Chip>(
            std::make_shared<logicalaccess::MifarePlusSL3Chip>(false));
    }
}

LLA_CARDS_MIFAREPLUS_API void
getMifarePlus_SL3_2KChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::static_pointer_cast<logicalaccess::Chip>(
            std::make_shared<logicalaccess::MifarePlusSL3Chip>(true));
    }
}

/**
 * Unknown security level.
 */
LLA_CARDS_MIFAREPLUS_API void
getMifarePlusSChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifarePlusSChip>();
    }
}

/**
 * Unknown security level.
 */
LLA_CARDS_MIFAREPLUS_API void
getMifarePlusXChip(std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (chip != nullptr)
    {
        *chip = std::make_shared<logicalaccess::MifarePlusXChip>();
    }
}

LLA_CARDS_MIFAREPLUS_API bool getChipInfoAt(unsigned int index, char *chipname,
                                            size_t chipnamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
        {"MifarePlus_SL0_4K", &getMifarePlus_SL0_4KChip},
        {"MifarePlus_SL0_2K", &getMifarePlus_SL0_2KChip},
        {"MifarePlus_SL1_4K", &getMifarePlus_SL1_4KChip},
        {"MifarePlus_SL1_2K", &getMifarePlus_SL1_2KChip},
        {"MifarePlus_SL3_4K", &getMifarePlus_SL3_4KChip},
        {"MifarePlus_SL3_2K", &getMifarePlus_SL3_2KChip},
        {"MifarePlusS", &getMifarePlusSChip},
        {"MifarePlusX", &getMifarePlusXChip}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen, getterfct);
}
}
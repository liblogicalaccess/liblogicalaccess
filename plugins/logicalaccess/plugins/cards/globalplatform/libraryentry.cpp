#include <memory>

#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformchip.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformkeydiversification.hpp>

extern "C"
{
    LLA_CARDS_GLOBALPLATFORM_API char *getLibraryName()
    {
        return (char *)"GlobalPlatform";
    }

    LLA_CARDS_GLOBALPLATFORM_API void
    getGlobalPlatformChip(std::shared_ptr<logicalaccess::Chip> *chip)
    {
        if (chip != nullptr)
            *chip = std::make_shared<logicalaccess::GlobalPlatformChip>();
    }

    LLA_CARDS_GLOBALPLATFORM_API void
    getJCOPChip(std::shared_ptr<logicalaccess::Chip> *chip)
    {
        if (chip != nullptr)
            *chip = std::make_shared<logicalaccess::JCOPChip>();
    }

    LLA_CARDS_GLOBALPLATFORM_API void getGlobalPlatformDiversification(
        std::shared_ptr<logicalaccess::KeyDiversification> *keydiversification)
    {
        if (keydiversification != nullptr)
            *keydiversification =
                std::make_shared<logicalaccess::GlobalPlatformKeyDiversification>();
    }

    LLA_CARDS_GLOBALPLATFORM_API bool getChipInfoAt(unsigned int index, char *chipname,
                                                    size_t chipnamelen, void **getterfct)
    {
        static const logicalaccess::PluginObjectInfo<logicalaccess::Chip> objects[] = {
            {CHIP_GLOBALPLATFORM, &getGlobalPlatformChip}, {CHIP_JCOP, &getJCOPChip}};
        return logicalaccess::getPluginObjectInfoAt(objects, index, chipname, chipnamelen,
                                                    getterfct);
    }
}

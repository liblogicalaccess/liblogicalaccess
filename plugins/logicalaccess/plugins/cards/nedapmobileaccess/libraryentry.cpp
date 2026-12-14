#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesschip.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

#include <cstdio>
#include <memory>

extern "C"
{

    LLA_CARDS_NEDAPMOBILEACCESS_API char *getLibraryName()
    {
        // Writable storage : the plugin ABI returns char * (no const_cast on a string literal)
        static char libraryName[] = "NedapMobileAccess";
        return libraryName;
    }

    LLA_CARDS_NEDAPMOBILEACCESS_API void getNedapMobileAccessChip(std::shared_ptr<logicalaccess::Chip> *chip)
    {
        if (chip == nullptr)
            return;

        *chip = std::make_shared<logicalaccess::NedapMobileAccessChip>();
    }

    LLA_CARDS_NEDAPMOBILEACCESS_API bool getChipInfoAt(unsigned int index, char *chipname, size_t chipnamelen,
                                                       void **getterfct)
    {
        if (chipname == nullptr || getterfct == nullptr || chipnamelen != PLUGINOBJECT_MAXLEN)
            return false;

        if (index != 0)
            return false;

        const int written = std::snprintf(chipname, chipnamelen, "%s", logicalaccess::CHIP_NEDAP_MOBILE_ACCESS);

        if (written < 0 || static_cast<size_t>(written) >= chipnamelen)
            return false;

        *getterfct = reinterpret_cast<void *>(&getNedapMobileAccessChip);

        return true;
    }

} // extern "C"
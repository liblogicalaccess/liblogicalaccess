#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesschip.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesscommands.hpp>

namespace logicalaccess
{

NedapMobileAccessChip::NedapMobileAccessChip()
    : ISO7816Chip(CHIP_NEDAP_MOBILE_ACCESS)
{
}

NedapMobileAccessChip::~NedapMobileAccessChip() = default;

std::string NedapMobileAccessChip::getGenericCardType() const
{
    return CHIP_NEDAP_MOBILE_ACCESS;
}

std::shared_ptr<NedapMobileAccessCommands> NedapMobileAccessChip::getNedapMobileAccessCommands() const
{
    return std::dynamic_pointer_cast<NedapMobileAccessCommands>(getCommands());
}

std::shared_ptr<CardService> NedapMobileAccessChip::getService(CardServiceType /*serviceType*/)
{
    return nullptr;
}

} // namespace logicalaccess
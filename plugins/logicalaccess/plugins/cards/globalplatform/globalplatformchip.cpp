/**
 * \file globalplatformchip.cpp
 * \brief Smart card with applets that can be managed.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformchip.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformappletservice.hpp>

namespace logicalaccess
{
std::shared_ptr<CardService> GlobalPlatformChip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_APPLET_MANAGEMENT)
        return std::make_shared<GlobalPlatformAppletService>(shared_from_this());
    return Chip::getService(serviceType);
}
}

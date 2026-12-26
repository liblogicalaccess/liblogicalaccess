/**
 * \file calypsochip.cpp
 * \brief Calypso card.
 */

#include <logicalaccess/plugins/cards/calypso/calypsochip.hpp>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsoaccessinfo.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsolocation.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsostoragecardservice.hpp>

namespace logicalaccess
{
CalypsoChip::CalypsoChip()
    : Chip(CHIP_CALYPSO)
{
}

std::shared_ptr<LocationNode> CalypsoChip::getRootLocationNode()
{
    auto rootNode = std::make_shared<LocationNode>();
    rootNode->setName(CHIP_CALYPSO);
    return rootNode;
}

std::shared_ptr<CardService> CalypsoChip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_STORAGE)
        return std::make_shared<CalypsoStorageCardService>(shared_from_this());
    return Chip::getService(serviceType);
}

std::shared_ptr<AccessInfo> CalypsoChip::createAccessInfo() const
{
    return std::make_shared<CalypsoAccessInfo>();
}

std::shared_ptr<Location> CalypsoChip::createLocation() const
{
    return std::make_shared<CalypsoLocation>();
}
}

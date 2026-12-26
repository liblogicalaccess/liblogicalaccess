/**
 * \file desfirefixedappchip.cpp
 * \brief Base of the cards which work like a DESFire EV2, but with a single application created
 * in factory (DESFire Light, NTAG DNA).
 */

#include <logicalaccess/plugins/cards/desfire/desfirefixedappchip.hpp>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1location.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirefixedappstoragecardservice.hpp>

namespace logicalaccess
{
namespace
{
std::shared_ptr<DESFireEV1Location> createApplicationLocation()
{
    auto location          = std::make_shared<DESFireEV1Location>();
    location->aid          = DESFIRE_FIXED_APPLICATION_AID;
    location->useEV1       = true;
    location->cryptoMethod = DF_KEY_AES;
    // Ask it to the card, each file has its own.
    location->securityLevel = CM_UNKNOWN;
    return location;
}
}

DESFireFixedAppChip::DESFireFixedAppChip(const std::string &ct, const std::string &name,
                                         const ByteVector &applicationName)
    : DESFireEV2Chip(ct)
    , d_name(name)
    , d_applicationName(applicationName)
{
}

std::shared_ptr<LocationNode> DESFireFixedAppChip::getRootLocationNode()
{
    auto rootNode = DESFireEV2Chip::getRootLocationNode();
    rootNode->setName(d_name);
    return rootNode;
}

std::shared_ptr<DESFireLocation> DESFireFixedAppChip::getApplicationLocation()
{
    return createApplicationLocation();
}

std::shared_ptr<Location> DESFireFixedAppChip::createLocation() const
{
    return createApplicationLocation();
}

std::shared_ptr<CardService> DESFireFixedAppChip::getService(CardServiceType serviceType)
{
    switch (serviceType)
    {
    case CST_STORAGE:
        return std::make_shared<DESFireFixedAppStorageCardService>(shared_from_this());
    case CST_ACCESS_CONTROL: return DESFireEV2Chip::getService(serviceType);
    // The ones of DESFire create applications and files, which these cards can't do.
    default: return Chip::getService(serviceType);
    }
}
}

/**
 * \file felicalitechip.cpp
 * \brief FeliCa Lite and FeliCa Lite-S chips.
 */

#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/felica/felicaliteaccessinfo.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitestoragecardservice.hpp>

namespace logicalaccess
{
FeliCaLiteChip::FeliCaLiteChip()
    : FeliCaLiteChip(CHIP_FELICALITE)
{
}

FeliCaLiteChip::FeliCaLiteChip(std::string ct)
    : FeliCaChip(ct)
{
}

std::shared_ptr<LocationNode> FeliCaLiteChip::getRootLocationNode()
{
    std::shared_ptr<LocationNode> rootNode = FeliCaChip::getRootLocationNode();
    rootNode->setName(isLiteS() ? "FeliCa Lite-S" : "FeliCa Lite");
    return rootNode;
}

std::shared_ptr<CardService> FeliCaLiteChip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_STORAGE)
        return std::make_shared<FeliCaLiteStorageCardService>(shared_from_this());
    return FeliCaChip::getService(serviceType);
}

std::shared_ptr<AccessInfo> FeliCaLiteChip::createAccessInfo() const
{
    return std::make_shared<FeliCaLiteAccessInfo>();
}

std::shared_ptr<FeliCaLiteCommands> FeliCaLiteChip::getFeliCaLiteCommands()
{
    const auto commands = getFeliCaCommands();
    if (!liteCommands_ || commands_ != commands)
    {
        liteCommands_ = std::make_shared<FeliCaLiteCommands>(commands, isLiteS());
        commands_     = commands;
    }
    return liteCommands_;
}

FeliCaLiteSChip::FeliCaLiteSChip()
    : FeliCaLiteChip(CHIP_FELICALITES)
{
}
}

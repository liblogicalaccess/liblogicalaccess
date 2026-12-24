/**
 * \file topazchip.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Topaz chip.
 */

#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>
#include <logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp>
#include <logicalaccess/plugins/cards/topaz/topazstoragecardservice.hpp>
#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/topaz/nfctag1cardservice.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>

namespace logicalaccess
{
TopazChip::TopazChip()
    : Chip(CHIP_TOPAZ)
{
    d_nbblocks = STATIC_BLOCKS;
}

TopazChip::~TopazChip()
{
}

unsigned short TopazChip::getNbBlocks(bool checkOnCard)
{
    if (checkOnCard)
    {
        d_nbblocks         = STATIC_BLOCKS;
        const auto commands = getTopazCommands();
        if (commands && commands->supportsDynamicMemory())
            d_nbblocks = readNbBlocks(*commands);
    }

    return d_nbblocks;
}

unsigned short TopazChip::readNbBlocks(TopazCommands &commands)
{
    ByteVector header;
    try
    {
        header = commands.readHeader();
    }
    catch (const std::exception &)
    {
        LOG(LogLevel::INFOS) << "Can't read the header of the Topaz.";
    }
    if (!header.empty() && header[0] == 0x11)
        return STATIC_BLOCKS;
    if (!header.empty() && header[0] == 0x12)
        return TOPAZ512_BLOCKS;

    try
    {
        // The size is also in the capability container of the NDEF cards.
        const ByteVector cc = commands.readPage(1);
        if (cc.size() >= 4 && cc[0] == 0xE1)
            return (std::max)(static_cast<unsigned short>(cc[2] + 1),
                              static_cast<unsigned short>(STATIC_BLOCKS));
        if (header.empty() && commands.readPage(TOPAZ512_BLOCKS - 1).size() == 8)
            return TOPAZ512_BLOCKS;
    }
    catch (const std::exception &)
    {
    }
    return STATIC_BLOCKS;
}

void TopazChip::checkRootLocationNodeName(std::shared_ptr<LocationNode> rootNode)
{
    unsigned short nbblocks = getNbBlocks(true);

    switch (nbblocks)
    {
    case 64: rootNode->setName("Topaz512"); break;
    default:;
    }
}

std::shared_ptr<LocationNode> TopazChip::getRootLocationNode()
{
    std::shared_ptr<LocationNode> rootNode;
    rootNode.reset(new LocationNode());

    rootNode->setName("Topaz");
    checkRootLocationNodeName(rootNode);

    for (unsigned short i = 0; i < getNbBlocks(); ++i)
    {
        addBlockNode(rootNode, i);
    }

    return rootNode;
}

void TopazChip::addBlockNode(std::shared_ptr<LocationNode> rootNode, int block)
{
    char tmpName[255];
    std::shared_ptr<LocationNode> sectorNode;
    sectorNode.reset(new LocationNode());

    sprintf(tmpName, "Block %d", block);
    sectorNode->setName(tmpName);
    sectorNode->setLength(8);
    sectorNode->setNeedAuthentication(true);

    std::shared_ptr<TopazLocation> location;
    location.reset(new TopazLocation());
    location->page  = block;
    location->byte_ = 0;

    sectorNode->setLocation(location);
    sectorNode->setParent(rootNode);
    rootNode->getChildrens().push_back(sectorNode);
}

std::shared_ptr<CardService> TopazChip::getService(CardServiceType serviceType)
{
    std::shared_ptr<CardService> service;

    switch (serviceType)
    {
    case CST_ACCESS_CONTROL:
        service.reset(new AccessControlCardService(shared_from_this()));
        break;
    case CST_STORAGE:
        service.reset(new TopazStorageCardService(shared_from_this()));
        break;
    case CST_NFC_TAG: service.reset(new NFCTag1CardService(shared_from_this())); break;
    default: break;
    }

    return service;
}

std::shared_ptr<AccessInfo> TopazChip::createAccessInfo() const
{
    std::shared_ptr<TopazAccessInfo> ret;
    ret.reset(new TopazAccessInfo());
    return ret;
}

std::shared_ptr<Location> TopazChip::createLocation() const
{
    std::shared_ptr<TopazLocation> ret;
    ret.reset(new TopazLocation());
    return ret;
}
}

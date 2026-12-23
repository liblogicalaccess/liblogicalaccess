#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL3Chip.hpp>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarecommands.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarelocation.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3accessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3storagecardservice.hpp>

using namespace logicalaccess;

namespace
{
std::shared_ptr<LocationNode> addNode(const std::shared_ptr<LocationNode> &parent,
                                      const std::string &name, int sector, int block,
                                      int length)
{
    auto location    = std::make_shared<MifareLocation>();
    location->sector = sector;
    location->block  = block;

    auto node = std::make_shared<LocationNode>();
    node->setName(name);
    node->setLength(length);
    node->setNeedAuthentication(true);
    node->setLocation(location);
    node->setParent(parent);
    parent->getChildrens().push_back(node);
    return node;
}
}

MifarePlusSL3Chip::MifarePlusSL3Chip(int is_2k)
    : Chip(is_2k ? "MifarePlus_SL3_2K" : "MifarePlus_SL3_4K")
    , nb_sectors_(is_2k ? 32 : 40)
{
}

std::shared_ptr<LocationNode> MifarePlusSL3Chip::getRootLocationNode()
{
    auto root = std::make_shared<LocationNode>();
    root->setName("Mifare Plus SL3");
    auto rootLocation    = std::make_shared<MifareLocation>();
    rootLocation->sector = -1;
    root->setLocation(rootLocation);

    for (int sector = 0; sector < nb_sectors_; ++sector)
    {
        const int blocks = MifareCommands::getNbBlocks(sector);
        auto node =
            addNode(root, "Sector " + std::to_string(sector), sector, -1, blocks * 16);
        for (int block = 0; block < blocks; ++block)
        {
            addNode(node, "Block " + std::to_string(block), sector, block, 16)
                ->setCanWrite(sector != 0 || block != 0);
        }
    }
    return root;
}

std::shared_ptr<AccessInfo> MifarePlusSL3Chip::createAccessInfo() const
{
    return std::make_shared<MifarePlusSL3AccessInfo>();
}

std::shared_ptr<Location> MifarePlusSL3Chip::createLocation() const
{
    return std::make_shared<MifareLocation>();
}

std::shared_ptr<CardService> MifarePlusSL3Chip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_STORAGE)
        return std::make_shared<MifarePlusSL3StorageCardService>(shared_from_this());
    return Chip::getService(serviceType);
}

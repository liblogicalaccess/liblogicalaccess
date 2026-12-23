/**
 * \file cps3chip.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 chip.
 */

#include <logicalaccess/plugins/cards/cps3/cps3chip.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3storagecardservice.hpp>
#include <logicalaccess/cards/locationnode.hpp>

namespace logicalaccess
{
CPS3Chip::CPS3Chip(std::string ct)
    : ISO7816Chip(ct)
{
}

CPS3Chip::CPS3Chip()
    : ISO7816Chip(CHIP_CPS3)
{
}

CPS3Chip::~CPS3Chip()
{
}

std::shared_ptr<LocationNode> CPS3Chip::getRootLocationNode()
{
    std::shared_ptr<LocationNode> rootNode;
    rootNode.reset(new LocationNode());

    rootNode->setName("CPS3");
    rootNode->setHasProperties(true);

    const auto addFile = [&](const std::string &name, unsigned short directory,
                             unsigned short fileid, size_t length) {
        auto location       = std::make_shared<CPS3Location>();
        location->directory = directory;
        location->fileid    = fileid;

        auto node = std::make_shared<LocationNode>();
        node->setName(name);
        node->setLocation(location);
        node->setLength(length);
        node->setParent(rootNode);
        rootNode->getChildrens().push_back(node);
    };
    addFile("Serial Number", CPS3_DF_MASTER, CPS3_EF_SERIAL_NUMBER, 12);
    addFile("Data", CPS3_DF_CPS, CPS3_EF_DATA, 4096);

    return rootNode;
}

std::shared_ptr<CardService> CPS3Chip::getService(CardServiceType serviceType)
{
    std::shared_ptr<CardService> service;

    switch (serviceType)
    {
    case CST_STORAGE:
        service.reset(new CPS3StorageCardService(shared_from_this()));
        break;
    default: service = ISO7816Chip::getService(serviceType); break;
    }

    return service;
}

std::shared_ptr<Location> CPS3Chip::createLocation() const
{
    std::shared_ptr<CPS3Location> ret;
    ret.reset(new CPS3Location());
    return ret;
}
}
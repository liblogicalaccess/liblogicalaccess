/**
 * \file legicprimechip.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Prime chip.
 */

#include <logicalaccess/plugins/cards/legicprime/legicprimechip.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimelocation.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>
#include <logicalaccess/cards/locationnode.hpp>

namespace logicalaccess
{
LegicPrimeChip::LegicPrimeChip()
    : Chip(CHIP_LEGICPRIME)
{
}

LegicPrimeChip::~LegicPrimeChip()
{
}

std::shared_ptr<LocationNode> LegicPrimeChip::getRootLocationNode()
{
    std::shared_ptr<LocationNode> rootNode;
    rootNode.reset(new LocationNode());

    rootNode->setName("Legic Prime");

    if (d_memory)
    {
        for (const auto &segment : d_memory->getSegments())
        {
            if (!segment.valid)
                continue;

            auto location     = std::make_shared<LegicPrimeLocation>();
            location->segment = segment.index;

            auto node = std::make_shared<LocationNode>();
            node->setName("Segment " + std::to_string(segment.index));
            node->setLength(segment.data.size());
            node->setUnit(1);
            node->setLocation(location);
            node->setCanWrite(false);
            node->setParent(rootNode);
            rootNode->getChildrens().push_back(node);
        }
    }

    return rootNode;
}

void LegicPrimeChip::setMemoryImage(const ByteVector &image)
{
    d_memory = std::make_shared<LegicPrimeMemory>(image);
    setChipIdentifier(d_memory->getUID());
}

std::shared_ptr<Location> LegicPrimeChip::createLocation() const
{
    return std::make_shared<LegicPrimeLocation>();
}
}
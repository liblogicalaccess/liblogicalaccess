/**
 * \file legicadvantchip.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Advant chip.
 */

#include <logicalaccess/plugins/cards/legicadvant/legicadvantchip.hpp>

#include <logicalaccess/cards/locationnode.hpp>

namespace logicalaccess
{
LegicAdvantChip::LegicAdvantChip()
    : Chip(CHIP_LEGICADVANT)
{
}

std::shared_ptr<LocationNode> LegicAdvantChip::getRootLocationNode()
{
    auto rootNode = std::make_shared<LocationNode>();
    rootNode->setName("Legic Advant");
    return rootNode;
}
}

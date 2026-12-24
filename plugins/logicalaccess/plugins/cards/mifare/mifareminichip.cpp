/**
 * \file mifareminichip.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Mini chip.
 */

#include <logicalaccess/plugins/cards/mifare/mifareminichip.hpp>

namespace logicalaccess
{
MifareMiniChip::MifareMiniChip()
    : MifareChip(CHIP_MIFAREMINI, 5)
{
}

MifareMiniChip::~MifareMiniChip()
{
}
}

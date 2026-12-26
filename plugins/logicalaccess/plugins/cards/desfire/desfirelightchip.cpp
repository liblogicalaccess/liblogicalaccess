/**
 * \file desfirelightchip.cpp
 * \brief MIFARE DESFire Light chip.
 */

#include <logicalaccess/plugins/cards/desfire/desfirelightchip.hpp>

namespace logicalaccess
{
DESFireLightChip::DESFireLightChip()
    : DESFireFixedAppChip(CHIP_DESFIRE_LIGHT, "MIFARE DESFire Light",
                          {0xA0, 0x00, 0x00, 0x03, 0x96, 0x56, 0x43, 0x41, 0x03, 0xF0, 0x15,
                           0x40, 0x00, 0x00, 0x00, 0x0B})
{
}
}

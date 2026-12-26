/**
 * \file desfirelightchip.hpp
 * \brief MIFARE DESFire Light chip.
 */

#ifndef LOGICALACCESS_DESFIRELIGHTCHIP_HPP
#define LOGICALACCESS_DESFIRELIGHTCHIP_HPP

#include <logicalaccess/plugins/cards/desfire/desfirefixedappchip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelightcommands.hpp>

namespace logicalaccess
{
#define CHIP_DESFIRE_LIGHT "DESFireLight"

/**
 * \brief A small DESFire with one application, 5 AES keys and 6 files created in factory: the
 * data files 0x00, 0x04 and 0x1F, the cyclic record file 0x01, the value file 0x03 and the
 * Transaction MAC file 0x0F.
 *
 * Only the AES secure messaging is supported, not the LRP one.
 */
class LLA_CARDS_DESFIRE_API DESFireLightChip : public DESFireFixedAppChip
{
  public:
    DESFireLightChip();

    std::shared_ptr<DESFireLightCommands> getDESFireLightCommands() const
    {
        return std::dynamic_pointer_cast<DESFireLightCommands>(getCommands());
    }
};
}

#endif /* LOGICALACCESS_DESFIRELIGHTCHIP_HPP */

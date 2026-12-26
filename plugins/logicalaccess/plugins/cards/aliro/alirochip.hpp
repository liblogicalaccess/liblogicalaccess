/**
 * \file alirochip.hpp
 * \brief Phone with an Aliro credential.
 */

#ifndef LOGICALACCESS_ALIROCHIP_HPP
#define LOGICALACCESS_ALIROCHIP_HPP

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocommands.hpp>

namespace logicalaccess
{
#define CHIP_ALIRO "Aliro"

/**
 * \brief A phone, or another device, with an Aliro credential. Its chip identifier may be
 * random: only the public key of the credential identifies it.
 */
class LLA_CARDS_ALIRO_API AliroChip : public Chip
{
  public:
    AliroChip()
        : Chip(CHIP_ALIRO)
    {
    }

    std::string getGenericCardType() const override
    {
        return CHIP_ALIRO;
    }

    std::shared_ptr<AliroCommands> getAliroCommands() const
    {
        return std::dynamic_pointer_cast<AliroCommands>(getCommands());
    }
};
}

#endif /* LOGICALACCESS_ALIROCHIP_HPP */

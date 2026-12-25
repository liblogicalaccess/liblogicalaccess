/**
 * \file legicadvantchip.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Advant chip.
 */

#ifndef LOGICALACCESS_LEGICADVANTCHIP_HPP
#define LOGICALACCESS_LEGICADVANTCHIP_HPP

#include <memory>
#include <string>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/legicadvant/lla_cards_legicadvant_api.hpp>
#include <logicalaccess/plugins/cards/legicprime/legiccommands.hpp>

namespace logicalaccess
{
#define CHIP_LEGICADVANT "LegicAdvant"

/**
 * \brief The Legic Advant chip class.
 *
 * It is an ISO 14443A or ISO 15693 card: every reader gets its identifier, but only a LEGIC
 * chip reads its segments. It can have the ATR of a DESFire card, so set the card type of
 * the reader unit to use it with PC/SC.
 */
class LLA_CARDS_LEGICADVANT_API LegicAdvantChip : public Chip
{
  public:
    LegicAdvantChip();

    /**
     * \brief Get the generic card type.
     * \return The generic card type.
     */
    std::string getGenericCardType() const override
    {
        return CHIP_LEGICADVANT;
    }

    /**
     * \brief Get the root location node.
     * \return The root location node.
     */
    std::shared_ptr<LocationNode> getRootLocationNode() override;

    /**
     * \brief Get the Legic commands.
     * \return The commands, null if the reader doesn't have a LEGIC chip.
     */
    std::shared_ptr<LegicCommands> getLegicCommands() const
    {
        return std::dynamic_pointer_cast<LegicCommands>(getCommands());
    }
};
}

#endif

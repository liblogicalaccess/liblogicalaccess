/**
 * \file legicprimechip.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Prime chip.
 */

#ifndef LOGICALACCESS_LEGICPRIMECHIP_HPP
#define LOGICALACCESS_LEGICPRIMECHIP_HPP

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/legicprime/legiccommands.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimememory.hpp>
#include <logicalaccess/plugins/cards/legicprime/lla_cards_legicprime_api.hpp>
#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CHIP_LEGICPRIME "LegicPrime"

/**
 * \brief The Legic Prime base chip class.
 */
class LLA_CARDS_LEGICPRIME_API LegicPrimeChip : public Chip
{
  public:
    /**
     * \brief Constructor.
     */
    LegicPrimeChip();

    /**
     * \brief Destructor.
     */
    virtual ~LegicPrimeChip();

    /**
     * \brief Get the generic card type.
     * \return The generic card type.
     */
    std::string getGenericCardType() const override
    {
        return CHIP_LEGICPRIME;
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

    /**
     * \brief Set the memory of the card, read by other means. The root location node then
     * has its segments, and the chip its identifier.
     * \param image The whole memory, as it is on the card.
     */
    void setMemoryImage(const ByteVector &image);

    /**
     * \brief Get the decoded memory.
     * \return The memory, null if it is unknown.
     */
    std::shared_ptr<const LegicPrimeMemory> getMemory() const
    {
        return d_memory;
    }

    /**
     * \brief Create a Legic Prime location.
     * \return The location.
     */
    std::shared_ptr<Location> createLocation() const override;

  private:
    std::shared_ptr<const LegicPrimeMemory> d_memory;
};
}

#endif
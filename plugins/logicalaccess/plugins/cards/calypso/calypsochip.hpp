/**
 * \file calypsochip.hpp
 * \brief Calypso card.
 */

#ifndef LOGICALACCESS_CALYPSOCHIP_HPP
#define LOGICALACCESS_CALYPSOCHIP_HPP

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsocommands.hpp>

namespace logicalaccess
{
#define CHIP_CALYPSO "Calypso"

/**
 * \brief A card with Calypso applications: Prime, Light or Basic.
 */
class LLA_CARDS_CALYPSO_API CalypsoChip : public Chip
{
  public:
    CalypsoChip();

    std::string getGenericCardType() const override
    {
        return CHIP_CALYPSO;
    }

    std::shared_ptr<LocationNode> getRootLocationNode() override;

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    std::shared_ptr<Location> createLocation() const override;

    std::shared_ptr<CalypsoCommands> getCalypsoCommands() const
    {
        return std::dynamic_pointer_cast<CalypsoCommands>(getCommands());
    }

    /**
     * \brief The ATR of the card, or empty if it is unknown. Calypso Prime revision 1 has no
     * other informations.
     */
    ByteVector getATR() const
    {
        return atr_;
    }

    void setATR(const ByteVector &atr)
    {
        atr_ = atr;
    }

  private:
    ByteVector atr_;
};
}

#endif /* LOGICALACCESS_CALYPSOCHIP_HPP */

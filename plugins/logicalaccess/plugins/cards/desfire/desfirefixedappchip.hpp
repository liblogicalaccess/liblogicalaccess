/**
 * \file desfirefixedappchip.hpp
 * \brief Base of the cards which work like a DESFire EV2, but with a single application created
 * in factory (DESFire Light, NTAG DNA).
 */

#ifndef LOGICALACCESS_DESFIREFIXEDAPPCHIP_HPP
#define LOGICALACCESS_DESFIREFIXEDAPPCHIP_HPP

#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirefixedappcommands.hpp>

namespace logicalaccess
{
class LLA_CARDS_DESFIRE_API DESFireFixedAppChip : public DESFireEV2Chip
{
  public:
    /**
     * \param ct The card type.
     * \param name The name of the card to show.
     * \param applicationName The ISO name of the application in factory.
     */
    DESFireFixedAppChip(const std::string &ct, const std::string &name,
                        const ByteVector &applicationName);

    std::shared_ptr<LocationNode> getRootLocationNode() override;

    std::shared_ptr<DESFireLocation> getApplicationLocation() override;

    /**
     * \brief Create a location in the single application of the card.
     */
    std::shared_ptr<Location> createLocation() const override;

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    /**
     * \brief Get the ISO name of the application, used to select it.
     */
    const ByteVector &getApplicationName() const
    {
        return d_applicationName;
    }

    /**
     * \brief Set the ISO name of the application, if it isn't the one in factory.
     */
    void setApplicationName(const ByteVector &applicationName)
    {
        d_applicationName = applicationName;
    }

    std::shared_ptr<DESFireFixedAppCommands> getDESFireFixedAppCommands() const
    {
        return std::dynamic_pointer_cast<DESFireFixedAppCommands>(getCommands());
    }

  private:
    std::string d_name;
    ByteVector d_applicationName;
};
}

#endif /* LOGICALACCESS_DESFIREFIXEDAPPCHIP_HPP */

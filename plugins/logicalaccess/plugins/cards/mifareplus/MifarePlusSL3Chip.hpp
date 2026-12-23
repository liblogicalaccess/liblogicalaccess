#pragma once

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifarepluschip.hpp>

namespace logicalaccess
{
class LLA_CARDS_MIFAREPLUS_API MifarePlusSL3Chip : public MifarePlusChip, public Chip
{
  public:
    explicit MifarePlusSL3Chip(int is_2k);

    int getSecurityLevel() const override
    {
        return 3;
    }

    /**
     * 32 sectors for a 2K card, 40 for a 4K one.
     */
    int getNbSectors() const
    {
        return nb_sectors_;
    }

    const std::string &getCardType() const override
    {
        return Chip::getCardType();
    }

    std::string getGenericCardType() const override
    {
        return Chip::getGenericCardType();
    }

    std::shared_ptr<Commands> getCommands() const override
    {
        return Chip::getCommands();
    }

    ByteVector getChipIdentifier() const override
    {
        return Chip::getChipIdentifier();
    }

    std::shared_ptr<LocationNode> getRootLocationNode() override;

    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    std::shared_ptr<Location> createLocation() const override;

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

  private:
    int nb_sectors_;
};
}

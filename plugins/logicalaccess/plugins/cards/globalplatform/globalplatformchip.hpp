/**
 * \file globalplatformchip.hpp
 * \brief Smart card with applets that can be managed.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMCHIP_HPP
#define LOGICALACCESS_GLOBALPLATFORMCHIP_HPP

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformcommands.hpp>
#include <logicalaccess/plugins/cards/globalplatform/jcopcommands.hpp>

namespace logicalaccess
{
#define CHIP_GLOBALPLATFORM "GlobalPlatform"
#define CHIP_JCOP "JCOP"

/**
 * \brief A GlobalPlatform card: most of the Java Card smart cards. It is never detected,
 * as its applets can be anything: its type must be set on the reader.
 */
class LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformChip : public Chip
{
  public:
    GlobalPlatformChip()
        : GlobalPlatformChip(CHIP_GLOBALPLATFORM)
    {
    }

    std::string getGenericCardType() const override
    {
        return CHIP_GLOBALPLATFORM;
    }

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    std::shared_ptr<GlobalPlatformCommands> getGlobalPlatformCommands() const
    {
        return std::dynamic_pointer_cast<GlobalPlatformCommands>(getCommands());
    }

  protected:
    explicit GlobalPlatformChip(std::string ct)
        : Chip(ct)
    {
    }
};

/**
 * \brief A JCOP card of NXP.
 */
class LLA_CARDS_GLOBALPLATFORM_API JCOPChip : public GlobalPlatformChip
{
  public:
    JCOPChip()
        : GlobalPlatformChip(CHIP_JCOP)
    {
    }

    std::shared_ptr<JCOPCommands> getJCOPCommands() const
    {
        return std::dynamic_pointer_cast<JCOPCommands>(getCommands());
    }
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMCHIP_HPP */

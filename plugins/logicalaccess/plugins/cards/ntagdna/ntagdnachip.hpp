/**
 * \file ntagdnachip.hpp
 * \brief Base of the NTAG DNA chips.
 */

#ifndef LOGICALACCESS_NTAGDNACHIP_HPP
#define LOGICALACCESS_NTAGDNACHIP_HPP

#include <logicalaccess/plugins/cards/desfire/desfirefixedappchip.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntagdnacommands.hpp>

namespace logicalaccess
{
/**
 * \brief A tag for a NFC phone, with one application created in factory and the secure
 * messaging of DESFire EV2.
 */
class LLA_CARDS_DESFIRE_API NTAGDNAChip : public DESFireFixedAppChip
{
  public:
    NTAGDNAChip(const std::string &ct, const std::string &name);

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    std::shared_ptr<NTAGDNACommands> getNTAGDNACommands() const
    {
        return std::dynamic_pointer_cast<NTAGDNACommands>(getCommands());
    }
};
}

#endif /* LOGICALACCESS_NTAGDNACHIP_HPP */

#pragma once

#include <logicalaccess/plugins/cards/iso7816/iso7816chip.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesscommands.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

constexpr char CHIP_NEDAP_MOBILE_ACCESS[] = "NedapMobileAccess";

class LLA_CARDS_NEDAPMOBILEACCESS_API NedapMobileAccessChip : public ISO7816Chip
{
  public:
    NedapMobileAccessChip();

    virtual ~NedapMobileAccessChip();

    std::string getGenericCardType() const override;

    std::shared_ptr<NedapMobileAccessCommands> getNedapMobileAccessCommands() const;

    /**
     * \brief No generic card service : ISO7816 storage and NFC Tag services do not apply to a NEDAP wallet credential.
     *
     * Credentials are read through NedapMobileAccessCommands::readCredential().
     */
    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    NedapMobileAccessChip(const NedapMobileAccessChip &)            = delete;
    NedapMobileAccessChip &operator=(const NedapMobileAccessChip &) = delete;
};

} // namespace logicalaccess

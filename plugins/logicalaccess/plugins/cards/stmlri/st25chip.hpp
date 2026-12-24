/**
 * \file st25chip.hpp
 * \brief STMicroelectronics ST25TV and ST25DV chips.
 */

#ifndef LOGICALACCESS_ST25CHIP_HPP
#define LOGICALACCESS_ST25CHIP_HPP

#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>
#include <logicalaccess/plugins/cards/stmlri/lla_cards_stmlri_api.hpp>

namespace logicalaccess
{
#define CHIP_ST25 "ST25"

/**
 * \brief The ST25TV and ST25DV chips: ISO 15693 cards, see STMicroCommands for the commands
 * that are specific to them.
 */
class LLA_CARDS_STMLRI_API ST25Chip : public ISO15693Chip
{
  public:
    ST25Chip();

    std::shared_ptr<LocationNode> getRootLocationNode() override;

    /**
     * \brief Get if an identifier is the one of a ST25TV or ST25DV.
     * \param uid The 8 bytes of the identifier, in any order.
     */
    static bool isST25(ByteVector uid);
};
}

#endif /* LOGICALACCESS_ST25CHIP_HPP */

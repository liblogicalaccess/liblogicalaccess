/**
 * \file mifareultralightcchip.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight chip.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTCCHIP_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTCCHIP_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightccommands.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CHIP_MIFAREULTRALIGHTC "MifareUltralightC"

/**
 * \brief The Mifare Ultralight C base chip class.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightCChip : public MifareUltralightChip
{
  public:
    /**
     * \brief Constructor.
     */
    MifareUltralightCChip();

    /**
     * \brief Destructor.
     */
    virtual ~MifareUltralightCChip();

    /**
     * \brief Get the number of blocks. It is always the same: the card isn't read, as it
     * refuses to read the key blocks and those protected by the key.
     */
    unsigned short getNbBlocks(bool checkOnCard = false) override;

    unsigned short getNbDataBlocks() override;

    ByteVector getLockBits(int page, int &lockBlock) override;

    /**
     * \brief Get a card service for this chip.
     * \param serviceType The card service type.
     * \return The card service.
     */
    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    /**
    * \brief Create default access informations.
    * \return Default access informations. Always null.
    */
    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    std::shared_ptr<TripleDESKey> getDefaultKey() const;

    /**
     * \brief Get the Mifare Ultralight C card provider for I/O access.
     * \return The Mifare Ultralight C card provider.
     */
    std::shared_ptr<MifareUltralightCCommands> getMifareUltralightCCommands() const
    {
        return std::dynamic_pointer_cast<MifareUltralightCCommands>(
            getMifareUltralightCommands());
    }

  protected:
    std::string getModelName() override;
};
}

#endif
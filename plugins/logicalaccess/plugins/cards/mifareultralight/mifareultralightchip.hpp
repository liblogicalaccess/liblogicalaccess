/**
 * \file mifareultralightchip.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight chip.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTCHIP_H
#define LOGICALACCESS_MIFAREULTRALIGHTCHIP_H

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/lla_cards_mifareultralight_api.hpp>
#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CHIP_MIFAREULTRALIGHT "MifareUltralight"

/**
 * \brief The Mifare Ultralight base chip class.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightChip : public Chip
{
  public:
    /**
     * \brief Constructor.
     */
    MifareUltralightChip();

    /**
     * \brief Constructor.
     * \param ct The card type.
     */
    explicit MifareUltralightChip(std::string ct);

    /**
     * \brief Destructor.
     */
    virtual ~MifareUltralightChip();

    /**
     * \brief Get the generic card type.
     * \return The generic card type.
     */
    std::string getGenericCardType() const override
    {
        return CHIP_MIFAREULTRALIGHT;
    }

    /**
     * \brief Get the root location node.
     * \return The root location node.
     */
    std::shared_ptr<LocationNode> getRootLocationNode() override;

    /**
     * \brief Get a card service for this chip.
     * \param serviceType The card service type.
     * \return The card service.
     */
    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    /**
     * \brief Get the number of blocks.
     * \return Number of blocks.
     */
    virtual unsigned short getNbBlocks(bool checkOnCard = false);

    /**
     * \brief Get the number of blocks NDEF data can use, from block 4. The lock,
     * configuration and key blocks behind them are not part of it.
     */
    virtual unsigned short getNbDataBlocks();

    /**
     * \brief Get what to write to set a page as read-only.
     *
     * From page 16, a lock bit covers a group of pages: they are all locked.
     *
     * \param page The page to lock.
     * \param lockBlock Receives the block to write.
     * \return The content to write. The card only adds the bits that are set.
     * \throw std::invalid_argument The page can't be locked, or its lock bit is unknown.
     */
    virtual ByteVector getLockBits(int page, int &lockBlock);

    /**
    * \brief Create default access informations.
    * \return Default access informations. Always null.
    */
    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    /**
    * \brief Create default location.
    * \return Default location.
    */
    std::shared_ptr<Location> createLocation() const override;

    /**
     * \brief Get the Mifare Ultralight commands.
     * \return The Mifare Ultralight commands.
     */
    std::shared_ptr<MifareUltralightCommands> getMifareUltralightCommands() const
    {
        return std::dynamic_pointer_cast<MifareUltralightCommands>(getCommands());
    }

  protected:
    /**
     * \brief Get a block with a single bit set.
     */
    static ByteVector singleBit(int byte, int bit);

    void addBlockNode(std::shared_ptr<LocationNode> rootNode, int block) const;

    /**
     * \brief Get the name of the model, shown by the root location node.
     */
    virtual std::string getModelName();

    /**
     * \brief Can the location tree offer to write on this block?
     */
    virtual bool canWriteBlock(int block) const;

    unsigned short d_nbblocks;
};
}

#endif
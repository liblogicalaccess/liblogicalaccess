/**
 * \file mifareultralightev1chip.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x chips.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1CHIP_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1CHIP_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1commands.hpp>

namespace logicalaccess
{
#define CHIP_MIFAREULTRALIGHTEV1 "MifareUltralightEV1"
#define CHIP_NTAG21X "NTAG21x"

/**
 * \brief The Mifare Ultralight EV1 chip class.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightEV1Chip : public MifareUltralightChip
{
  public:
    MifareUltralightEV1Chip();

    /**
     * \brief Get the card type a version belongs to.
     * \return The card type, empty for other products.
     */
    static std::string cardTypeFromVersion(const MifareUltralightVersion &version);

    /**
     * \brief Set the version read from the card. It gives the exact model and size.
     *
     * If it isn't set, the card is asked when needed.
     */
    void setVersion(const MifareUltralightVersion &version);

    unsigned short getNbBlocks(bool checkOnCard = false) override;

    unsigned short getNbDataBlocks() override;

    ByteVector getLockBits(int page, int &lockBlock) override;

    /**
     * \brief Get the block of the password. The one of the PACK follows.
     */
    int getPasswordBlock();

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    /**
     * \brief Get the Mifare Ultralight EV1 commands.
     * \return The commands, null if the reader can't send them.
     */
    std::shared_ptr<MifareUltralightEV1Commands> getMifareUltralightEV1Commands() const
    {
        return std::dynamic_pointer_cast<MifareUltralightEV1Commands>(getCommands());
    }

  protected:
    explicit MifareUltralightEV1Chip(std::string ct);

    std::string getModelName() override;

    bool canWriteBlock(int block) const override;

  private:
    struct Model;

    static const Model *findModel(const MifareUltralightVersion &version);

    /// Ask the card for its model if it isn't known yet. Return false if it doesn't tell.
    bool loadModel();

    const Model *d_model = nullptr;
};

/**
 * \brief The NTAG21x chip class: NTAG210, 212, 213, 215 and 216. They work like a Mifare
 * Ultralight EV1.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API NTAG21xChip : public MifareUltralightEV1Chip
{
  public:
    NTAG21xChip()
        : MifareUltralightEV1Chip(CHIP_NTAG21X)
    {
    }
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTEV1CHIP_HPP */

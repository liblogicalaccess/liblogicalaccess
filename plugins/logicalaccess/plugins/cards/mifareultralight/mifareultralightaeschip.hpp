/**
 * \file mifareultralightaeschip.hpp
 * \brief Mifare Ultralight AES chip.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTAESCHIP_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTAESCHIP_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaescommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>

namespace logicalaccess
{
#define CHIP_MIFAREULTRALIGHTAES "MifareUltralightAES"

/**
 * \brief The Mifare Ultralight AES chip class (MF0AES20 and MF0AESH20).
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightAESChip : public MifareUltralightChip
{
  public:
    MifareUltralightAESChip();

    /**
     * \brief Is this the version of a Mifare Ultralight AES?
     */
    static bool hasVersion(const MifareUltralightVersion &version);

    unsigned short getNbBlocks(bool checkOnCard = false) override;

    unsigned short getNbDataBlocks() override;

    ByteVector getLockBits(int page, int &lockBlock) override;

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    /**
     * \brief Get the Mifare Ultralight AES commands.
     * \return The commands, null if the reader can't send them.
     */
    std::shared_ptr<MifareUltralightAESCommands> getMifareUltralightAESCommands() const
    {
        return std::dynamic_pointer_cast<MifareUltralightAESCommands>(getCommands());
    }

  protected:
    std::string getModelName() override;

    bool canWriteBlock(int block) const override;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTAESCHIP_HPP */

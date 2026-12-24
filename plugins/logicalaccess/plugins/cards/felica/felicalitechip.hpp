/**
 * \file felicalitechip.hpp
 * \brief FeliCa Lite and FeliCa Lite-S chips.
 */

#ifndef LOGICALACCESS_FELICALITECHIP_HPP
#define LOGICALACCESS_FELICALITECHIP_HPP

#include <logicalaccess/plugins/cards/felica/felicachip.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitecommands.hpp>

namespace logicalaccess
{
#define CHIP_FELICALITE "FeliCaLite"
#define CHIP_FELICALITES "FeliCaLiteS"

/**
 * \brief The FeliCa Lite chip: 14 blocks, and a key to check the card and the data it
 * returns.
 */
class LLA_CARDS_FELICA_API FeliCaLiteChip : public FeliCaChip
{
  public:
    FeliCaLiteChip();

    std::shared_ptr<LocationNode> getRootLocationNode() override;

    std::shared_ptr<CardService> getService(CardServiceType serviceType) override;

    std::shared_ptr<AccessInfo> createAccessInfo() const override;

    /**
     * \brief Get the security features. The session is kept between the calls.
     */
    std::shared_ptr<FeliCaLiteCommands> getFeliCaLiteCommands();

    /** \brief Get if the chip can also authenticate the reader. */
    virtual bool isLiteS() const
    {
        return false;
    }

  protected:
    explicit FeliCaLiteChip(std::string ct);

  private:
    std::shared_ptr<FeliCaCommands> commands_;
    std::shared_ptr<FeliCaLiteCommands> liteCommands_;
};

/**
 * \brief The FeliCa Lite-S chip, or a FeliCa Link in Lite-S mode: a FeliCa Lite that can
 * also authenticate the reader, and check the MAC of the data to write.
 */
class LLA_CARDS_FELICA_API FeliCaLiteSChip : public FeliCaLiteChip
{
  public:
    FeliCaLiteSChip();

    bool isLiteS() const override
    {
        return true;
    }
};
}

#endif /* LOGICALACCESS_FELICALITECHIP_HPP */

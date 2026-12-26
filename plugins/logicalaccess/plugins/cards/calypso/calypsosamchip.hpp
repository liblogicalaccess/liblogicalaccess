/**
 * \file calypsosamchip.hpp
 * \brief Calypso SAM.
 */

#ifndef LOGICALACCESS_CALYPSOSAMCHIP_HPP
#define LOGICALACCESS_CALYPSOSAMCHIP_HPP

#include <logicalaccess/cards/samchip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamcommands.hpp>

namespace logicalaccess
{
#define CHIP_CALYPSOSAM "CalypsoSAM"

enum class CalypsoSAMProduct
{
    UNKNOWN,
    SAM_C1,
    HSM_C1,
    SAM_S1DX, /**< SAM-S1 D0 to D7 */
    SAM_S1E1
};

/**
 * \brief A SAM for Calypso cards.
 */
class LLA_CARDS_CALYPSO_API CalypsoSAMChip : public SAMChip
{
  public:
    CalypsoSAMChip();

    std::shared_ptr<LocationNode> getRootLocationNode() override;

    /**
     * \brief Is it the ATR of a Calypso SAM?
     */
    static bool isCalypsoSAMATR(const ByteVector &atr);

    /**
     * \brief Set the product and the serial number from the ATR of the SAM.
     */
    void setATR(const ByteVector &atr);

    /**
     * \brief The product. A SAM without a known ATR is used as a SAM-C1.
     */
    CalypsoSAMProduct getProduct() const
    {
        return product_;
    }

    void setProduct(CalypsoSAMProduct product)
    {
        product_ = product;
    }

    /**
     * \brief The class byte of its commands.
     */
    unsigned char getClassByte() const;

    /**
     * \brief The size of the longest command, or answer, of a card in a secure session.
     */
    size_t getMaxDigestDataLength() const;

    /**
     * \brief Can it do the sessions with signatures of 8 bytes?
     */
    bool hasExtendedMode() const;

    std::shared_ptr<CalypsoSAMCommands> getCalypsoSAMCommands() const
    {
        return std::dynamic_pointer_cast<CalypsoSAMCommands>(getCommands());
    }

  private:
    CalypsoSAMProduct product_ = CalypsoSAMProduct::SAM_C1;
};
}

#endif /* LOGICALACCESS_CALYPSOSAMCHIP_HPP */

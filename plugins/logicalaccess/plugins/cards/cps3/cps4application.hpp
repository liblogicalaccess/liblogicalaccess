/**
 * \file cps4application.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ANS DESFire application of the CPS4 cards.
 */

#ifndef LOGICALACCESS_CPS4APPLICATION_HPP
#define LOGICALACCESS_CPS4APPLICATION_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/cps3/lla_cards_cps3_api.hpp>

#include <memory>
#include <string>

namespace logicalaccess
{
class DESFireEV1Chip;
class ISO7816Commands;

/**
 * \brief The files of the ANS application, by DESFire file number.
 */
enum CPS4File : unsigned char
{
    CPS4_FILE_NATIONAL_ID   = 0x01, /**< Identifier of the holder (IDNAT) */
    CPS4_FILE_CARD_ID       = 0x02, /**< Logical identifier of the card (IDCARD) */
    CPS4_FILE_SERIAL_NUMBER = 0x03, /**< Serial number of the card (SN) */
    CPS4_FILE_SIGNATURE     = 0x04, /**< Signature of the three identifiers (SDA) */
    CPS4_FILE_DATA          = 0x05  /**< Free data (DATA) */
};

/**
 * \brief Access to the ANS application of a CPS4 card, which is a DESFire EV3 when contactless.
 *
 * From ANS_CPSV4_0010, for cards from R4V2. Everything here is free to read by default, but the
 * holder may have disabled or protected the card and national identifiers.
 * \remarks Any DESFire authentication is lost, and the root is selected once done.
 */
class LLA_CARDS_CPS3_API CPS4Application
{
  public:
    /**
     * \brief Constructor.
     * \param chip The DESFire chip, usually a DESFireEV3Chip.
     */
    explicit CPS4Application(std::shared_ptr<DESFireEV1Chip> chip);

    /**
     * \brief Check if the card has the ANS application. This is how to recognize a CPS4 card.
     */
    bool isPresent();

    /**
     * \brief Read the whole content of a file.
     */
    ByteVector readFile(CPS4File file);

    /**
     * \brief Get the serial number of the card, the identifier to use for enrollment.
     * \return The 19 digits.
     */
    std::string getSerialNumber();

    /**
     * \brief Get the logical identifier of the card.
     * \return The 10 digits.
     */
    std::string getCardIdentifier();

    /**
     * \brief Get the national identifier of the holder. This is personal data.
     */
    std::string getNationalIdentifier();

  private:
    std::shared_ptr<ISO7816Commands> getISO7816Commands() const;

    void selectApplet();

    void selectApplication();

    /**
     * \brief Give the card back to the native commands, with a known state.
     */
    void selectRoot() noexcept;

    std::shared_ptr<DESFireEV1Chip> chip_;
};
}

#endif

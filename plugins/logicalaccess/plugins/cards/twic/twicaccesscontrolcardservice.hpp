/**
 * \file twicaccesscontrolcardservice.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Twic Access Control Card service.
 */

#ifndef LOGICALACCESS_TWICACCESSCONTROLCARDSERVICE_HPP
#define LOGICALACCESS_TWICACCESSCONTROLCARDSERVICE_HPP

#include <logicalaccess/plugins/cards/twic/twicchip.hpp>
#include <logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp>
#include <logicalaccess/services/accesscontrol/formats/fascn200bitformat.hpp>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace logicalaccess
{
#define TWIC_ACCESSCONTROL_CARDSERVICE "TwicAccessControl"

/**
 * \brief The outcome of the verification of a card, see TwicAccessControlCardService::verifyCard().
 */
struct LLA_CARDS_TWIC_API TwicVerificationResult
{
    /**
     * \brief The Cardholder Unique Identifier is signed by a trusted issuer. It may be a copy.
     */
    bool dataGenuine = false;

    /**
     * \brief The card proved that it is the one which was issued with this FASC-N.
     */
    bool cardGenuine = false;

    /**
     * \brief The expiration date is not known to be in the future, or today.
     */
    bool expired = true;

    /**
     * \brief The FASC-N of the card, null if it could not be read. Only trust it if
     * isGenuine(). Canceled cards are not detected: look for it in the Canceled Card List
     * of the TSA.
     */
    std::shared_ptr<FASCN200BitFormat> fascn;

    /**
     * \brief The reasons of the failures.
     */
    std::vector<std::string> errors;

    bool isGenuine() const
    {
        return dataGenuine && cardGenuine && !expired;
    }
};

/**
 * \brief The Twic access control card service class.
 */
class LLA_CARDS_TWIC_API TwicAccessControlCardService : public AccessControlCardService
{
  public:
    /**
     * \brief Constructor.
     * \param chip The associated chip.
     */
    explicit TwicAccessControlCardService(std::shared_ptr<Chip> chip);

    /**
     * \brief Destructor.
     */
    ~TwicAccessControlCardService();

    std::string getCSType() override
    {
        return TWIC_ACCESSCONTROL_CARDSERVICE;
    }

    /**
     * \brief Read format from the card.
     * \param format The format to read.
     * \param location The format location.
     * \param aiToUse The key's informations to use.
     * \return The format read on success, null otherwise.
     */
    std::shared_ptr<Format> readFormat(std::shared_ptr<Format> format,
                                       std::shared_ptr<Location> location,
                                       std::shared_ptr<AccessInfo> aiToUse) override;

    /**
     * \brief Write format to the card.
     * \param format The format to write.
     * \param location The format location.
     * \param aiToUse The key's informations to use.
     * \param aiToWrite The key's informations to write.
     * \return True on success, false otherwise.
     */
    bool writeFormat(std::shared_ptr<Format> format, std::shared_ptr<Location> location,
                     std::shared_ptr<AccessInfo> aiToUse,
                     std::shared_ptr<AccessInfo> aiToWrite) override;

    /**
    * \brief Get the supported format list.
    * \return The format list.
    */
    FormatList getSupportedFormatList() override;

    /**
     * \brief Check that the card is genuine. This is optional: reading a card never does it.
     *
     * Legacy cards only support it with the contact interface, because it needs their PIV
     * application. That application may be selected afterwards.
     * \param trustedCertificates The certificates of the TWIC issuing authorities ("CA1", RSA
     * and ECC), DER or PEM encoded, one per item.
     * \param now The time to use for the validity periods.
     * \return The result. Problems with the card are reported there rather than thrown.
     * \throws LibLogicalAccessException if a trusted certificate cannot be read.
     */
    TwicVerificationResult
    verifyCard(const std::vector<ByteVector> &trustedCertificates,
               std::chrono::system_clock::time_point now = std::chrono::system_clock::now());

  protected:
    std::shared_ptr<TwicChip> getTwicChip() const
    {
        return std::dynamic_pointer_cast<TwicChip>(getChip());
    }
};
}

#endif
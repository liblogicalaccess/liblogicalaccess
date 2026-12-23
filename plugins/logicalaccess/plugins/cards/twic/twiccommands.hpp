/**
 * \file twiccommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Twic commands.
 */

#ifndef LOGICALACCESS_TWICCOMMANDS_HPP
#define LOGICALACCESS_TWICCOMMANDS_HPP

#include <logicalaccess/cards/accessinfo.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816commands.hpp>
#include <logicalaccess/plugins/cards/twic/twiclocation.hpp>
#include <logicalaccess/plugins/cards/twic/lla_cards_twic_api.hpp>

#include <cstdint>

namespace logicalaccess
{
/**
 * \brief Data models of the TWIC application, each one extends the previous ones.
 */
enum TwicDataModel : uint16_t
{
    TWIC_DATA_MODEL_UNKNOWN    = 0x0000,
    TWIC_DATA_MODEL_LEGACY     = 0x0101,
    TWIC_DATA_MODEL_NEXGEN_V8  = 0x0103,
    TWIC_DATA_MODEL_NEXGEN_V10 = 0x0104
};

/**
 * \brief The Twic commands class.
 */
class LLA_CARDS_TWIC_API TwicCommands
{
  public:
    virtual ~TwicCommands() = default;

    static size_t getMinimumBytesRepresentation(size_t value);

    static size_t getMaximumDataObjectLength(int64_t dataObject);

    static size_t getMaximumTagLength(int64_t dataObject, unsigned char tag);

    static size_t getValueFromBytes(unsigned char *data, size_t datalength);

    /**
     * \brief Get the current length for a data object.
     * \param dataObject The data object.
     * \param withObjectLength Add header that describe the object length to the total
     * number, or not.
     * \return The current data object length.
     */
    size_t getDataObjectLength(int64_t dataObject, bool withObjectLength = false);

    /**
     * \brief Get the value of a tag within a data object.
     * \param location The data object and the tag.
     * \param data The data object.
     * \param datalen The data object length.
     * \param datatag The buffer for the value, or null to only get its length.
     * \param datataglen The buffer length, replaced by the length of the value.
     * \return True on success, false if there is no such tag or if the buffer is too small.
     */
    static bool getTagData(std::shared_ptr<TwicLocation> location, void *data,
                           size_t datalen, void *datatag, size_t &datataglen);

    /**
     * \brief Select the TWIC application.
     */
    virtual void selectTWICApplication() = 0;

    /**
     * \brief Select the PIV application, which has the card authentication key of legacy cards.
     */
    virtual void selectPIVApplication() = 0;

    /**
     * \brief Have a challenge signed by the card authentication key of the selected application.
     * \param algorithm The algorithm identifier, see PIVCardChallenge.
     * \param challenge The data to sign.
     * \return The signature.
     */
    virtual ByteVector signChallenge(unsigned char algorithm, const ByteVector &challenge) = 0;

    /**
     * \brief Get the data model of the card, known once the application is selected.
     * \return One of TwicDataModel, or another value for a later model. The most
     * significant bit is set on test cards.
     */
    uint16_t getDataModel() const;

    /**
     * \brief Read a whole data object. The application must be selected.
     * \param dataObject The data object.
     * \return The data object with its header, empty if it was never initialized.
     */
    ByteVector getDataObject(int64_t dataObject);

    /**
     * \brief Get the Unsigned Cardholder Unique Identifier.
     * \param data The data buffer.
     * \param dataLength The buffer length.
     * \return True on success, false otherwise.
     */
    virtual ByteVector getUnsignedCardholderUniqueIdentifier() = 0;

    /**
     * \brief Get the TWIC Privacy Key.
     * \param data The data buffer.
     * \param dataLength The buffer length.
     * \return True on success, false otherwise.
     * \remarks Only accessible with the contact chip.
     */
    virtual ByteVector getTWICPrivacyKey() = 0;

    /**
     * \brief Get the Cardholder Unique Identifier.
     * \param data The data buffer.
     * \param dataLength The buffer length.
     * \return True on success, false otherwise.
     */
    virtual ByteVector getCardholderUniqueIdentifier() = 0;

    /**
     * \brief Get the Cardholder Fingerprints.
     * \param data The data buffer.
     * \param dataLength The buffer length.
     * \return True on success, false otherwise.
     */
    virtual ByteVector getCardHolderFingerprints() = 0;

    /**
     * \brief Get the Security Object.
     * \param data The data buffer.
     * \param dataLength The buffer length.
     * \return True on success, false otherwise.
     */
    virtual ByteVector getSecurityObject() = 0;

	virtual std::shared_ptr<ISO7816Commands> getISO7816Commands() const
    {
        return std::shared_ptr<ISO7816Commands>();
    }

  protected:
    /**
     * \brief Get the data model from the response to the selection of the application.
     * \param partialAid The selected identifier, without the version.
     * \param response The response of the card.
     */
    static uint16_t parseDataModel(const ByteVector &partialAid, const ByteVector &response);

    uint16_t dataModel_ = TWIC_DATA_MODEL_UNKNOWN;
};
}

#endif
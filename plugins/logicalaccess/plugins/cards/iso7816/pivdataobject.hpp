/**
 * \file pivdataobject.hpp
 * \brief Data objects of PIV cards, and of the cards sharing them such as TWIC.
 */

#ifndef LOGICALACCESS_PIVDATAOBJECT_HPP
#define LOGICALACCESS_PIVDATAOBJECT_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/iso7816/lla_cards_iso7816_api.hpp>
#include <logicalaccess/services/accesscontrol/formats/fascn200bitformat.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace logicalaccess
{
/* Identifiers of data objects, see NIST SP 800-73 part 1. */
enum PIVObjectId : uint32_t
{
    PIV_OBJECT_CARD_AUTHENTICATION_CERTIFICATE = 0x5FC101,
    PIV_OBJECT_CHUID                           = 0x5FC102,
    PIV_OBJECT_UNSIGNED_CHUID                  = 0x5FC104, /* TWIC only */
    PIV_OBJECT_PIV_AUTHENTICATION_CERTIFICATE  = 0x5FC105
};

/* Tags of the elements within the data objects. */
enum PIVElementTag : uint8_t
{
    PIV_TAG_FASCN            = 0x30,
    PIV_TAG_GUID             = 0x34,
    PIV_TAG_EXPIRATION_DATE  = 0x35,
    PIV_TAG_ISSUER_SIGNATURE = 0x3E,
    PIV_TAG_CERTIFICATE      = 0x70
};

/**
 * \brief A data object read from a card, whatever the way it was read.
 *
 * Signatures are not checked: the content does not prove that the card is genuine, see
 * PIVVerifier for this.
 */
class LLA_CARDS_ISO7816_API PIVDataObject
{
  public:
    /**
     * \brief Parse a whole data object.
     * \param objectId The identifier of the object.
     * \param data The object, with or without its 0x53 wrapper. Empty if the card has no such object.
     * \throws LibLogicalAccessException if the data are malformed or truncated.
     */
    PIVDataObject(uint32_t objectId, const ByteVector &data);

    /**
     * \brief Create a data object from the answer to the request of one of its elements.
     * \param objectId The identifier of the object.
     * \param tag The tag of the requested element.
     * \param data The value of the element, the element with its tag and length, or the whole object.
     */
    static PIVDataObject fromElement(uint32_t objectId, uint8_t tag, const ByteVector &data);

    uint32_t getObjectId() const;

    /**
     * \brief Whether the object has no element at all.
     */
    bool empty() const;

    bool has(uint8_t tag) const;

    /**
     * \brief Get the value of an element.
     * \throws LibLogicalAccessException if the object does not have it.
     */
    ByteVector get(uint8_t tag) const;

    /**
     * \brief Get the elements but one as the card encodes them, which is what is signed.
     * \param tag The tag to leave out.
     */
    ByteVector getContentWithout(uint8_t tag) const;

    /**
     * \brief Get the FASC-N of a CHUID.
     */
    std::shared_ptr<FASCN200BitFormat> getFASCN() const;

    /**
     * \brief Get the GUID of a CHUID, 16 bytes.
     */
    ByteVector getGUID() const;

    /**
     * \brief Get the expiration date of a CHUID, as YYYYMMDD.
     */
    std::string getExpirationDate() const;

  private:
    explicit PIVDataObject(uint32_t objectId);

    uint32_t objectId_;
    ByteVector content_;
    std::vector<TLVPtr> elements_;
};
}

#endif /* LOGICALACCESS_PIVDATAOBJECT_HPP */

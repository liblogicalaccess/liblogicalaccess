/**
 * \file desfireaccessinfo.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief DESFireAccessInfo.
 */

#ifndef LOGICALACCESS_DESFIREACCESSINFO_HPP
#define LOGICALACCESS_DESFIREACCESSINFO_HPP

#include <logicalaccess/cards/accessinfo.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>

namespace logicalaccess
{
/**
 * \brief A DESFire access informations.
 */
class LLA_CARDS_DESFIRE_API DESFireAccessInfo : public AccessInfo
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    /**
     * \brief Constructor.
     */
    DESFireAccessInfo();

    /**
     * \brief Destructor.
     */
    virtual ~DESFireAccessInfo();

    /**
     * \brief Generate pseudo-random DESFire access informations.
     */
    void generateInfos() override;

    /**
     * \brief Get the card type for this access infos.
     * \return The card type.
     */
    std::string getCardType() const override;

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief UnSerialize a XML node to the current object.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

    /**
     * \brief Equality operator
     * \param ai Access infos to compare.
     * \return True if equals, false otherwise.
     */
    bool operator==(const AccessInfo &ai) const override;

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief The master card key.
     */
    std::shared_ptr<DESFireKey> masterCardKey;

    /**
     * \brief The master application key.
     */
    std::shared_ptr<DESFireKey> masterApplicationKey;

    /**
     * \brief The read key.
     */
    std::shared_ptr<DESFireKey> readKey;

    /**
     * \brief The write key.
     */
    std::shared_ptr<DESFireKey> writeKey;

    /**
     * \brief Optional key of the application, to get the real UID of the cards with a random UID.
     *
     * It is used before the other keys, so that these can be diversified with the real UID: it
     * cannot be diversified with the UID itself. Empty if not used.
     *
     * Current limitation: the key has to be on the same application as the data. A key of
     * another application, or of the card itself, is not supported for now.
     */
    std::shared_ptr<DESFireKey> uidKey;

    /**
     * \brief The read key number.
     */
    unsigned char readKeyno;

    /**
     * \brief The write key number.
     */
    unsigned char writeKeyno;

    /**
     * \brief The UID key number.
     */
    unsigned char uidKeyno;
};
}

#endif /* LOGICALACCESS_DESFIREACCESSINFO_HPP */
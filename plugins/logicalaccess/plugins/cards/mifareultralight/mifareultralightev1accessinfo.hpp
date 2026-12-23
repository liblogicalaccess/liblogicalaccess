/**
 * \file mifareultralightev1accessinfo.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x access informations.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1ACCESSINFO_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1ACCESSINFO_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightpassword.hpp>

namespace logicalaccess
{
/**
 * \brief The access informations of a Mifare Ultralight EV1 or NTAG21x.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightEV1AccessInfo
    : public MifareUltralightAccessInfo
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    MifareUltralightEV1AccessInfo();

    void generateInfos() override;

    std::string getCardType() const override;

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override;

    bool operator==(const AccessInfo &ai) const override;

    /**
     * \brief The password. If it is empty, none is sent to the card.
     */
    std::shared_ptr<MifareUltralightPassword> password;

    /**
     * \brief The expected answer to the password. If it is empty, it isn't checked.
     */
    std::shared_ptr<MifareUltralightPassword> pack;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTEV1ACCESSINFO_HPP */

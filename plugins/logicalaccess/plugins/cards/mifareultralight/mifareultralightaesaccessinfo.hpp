/**
 * \file mifareultralightaesaccessinfo.hpp
 * \brief Mifare Ultralight AES access informations.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTAESACCESSINFO_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTAESACCESSINFO_HPP

#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaccessinfo.hpp>

namespace logicalaccess
{
/**
 * \brief The access informations of a Mifare Ultralight AES.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightAESAccessInfo
    : public MifareUltralightAccessInfo
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    MifareUltralightAESAccessInfo();

    void generateInfos() override;

    std::string getCardType() const override;

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override;

    bool operator==(const AccessInfo &ai) const override;

    /**
     * \brief The data protection key. If it is empty, there is no authentication.
     */
    std::shared_ptr<AES128Key> key;

    /**
     * \brief Is secure messaging enabled on the card? To write access informations, this
     * isn't used: the settings of the card aren't changed.
     */
    bool secureMessaging = false;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTAESACCESSINFO_HPP */

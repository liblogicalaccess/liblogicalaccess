/**
 * \file felicaliteaccessinfo.hpp
 * \brief FeliCa Lite and FeliCa Lite-S access informations.
 */

#ifndef LOGICALACCESS_FELICALITEACCESSINFO_HPP
#define LOGICALACCESS_FELICALITEACCESSINFO_HPP

#include <logicalaccess/cards/accessinfo.hpp>
#include <logicalaccess/cards/tripledeskey.hpp>
#include <logicalaccess/plugins/cards/felica/lla_cards_felica_api.hpp>

namespace logicalaccess
{
/**
 * \brief The access informations of a FeliCa Lite or FeliCa Lite-S.
 */
class LLA_CARDS_FELICA_API FeliCaLiteAccessInfo : public AccessInfo
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    FeliCaLiteAccessInfo();

    void generateInfos() override;

    std::string getCardType() const override;

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override;

    bool operator==(const AccessInfo &ai) const override;

    /**
     * \brief The card key, in the order of the CK block. An empty key means no
     * authentication.
     */
    std::shared_ptr<TripleDESKey> key;
};
}

#endif /* LOGICALACCESS_FELICALITEACCESSINFO_HPP */

/**
 * \file mifareultralightaesaccessinfo.cpp
 * \brief Mifare Ultralight AES access informations.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaeschip.hpp>

namespace logicalaccess
{
MifareUltralightAESAccessInfo::MifareUltralightAESAccessInfo()
    : key(std::make_shared<AES128Key>())
{
}

void MifareUltralightAESAccessInfo::generateInfos()
{
    MifareUltralightAccessInfo::generateInfos();
    key->fromString(generateSimpleKey(AES128_KEY_SIZE));
}

std::string MifareUltralightAESAccessInfo::getCardType() const
{
    return CHIP_MIFAREULTRALIGHTAES;
}

void MifareUltralightAESAccessInfo::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node, keyNode;
    MifareUltralightAccessInfo::serialize(node);
    key->serialize(keyNode);
    node.add_child("Key", keyNode);
    node.put("SecureMessaging", secureMessaging);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void MifareUltralightAESAccessInfo::unSerialize(boost::property_tree::ptree &node)
{
    MifareUltralightAccessInfo::unSerialize(
        node.get_child(MifareUltralightAccessInfo::getDefaultXmlNodeName()));
    key->unSerialize(node.get_child("Key"), "");
    secureMessaging = node.get_child("SecureMessaging").get_value<bool>();
}

std::string MifareUltralightAESAccessInfo::getDefaultXmlNodeName() const
{
    return "MifareUltralightAESAccessInfo";
}

bool MifareUltralightAESAccessInfo::operator==(const AccessInfo &ai) const
{
    const auto *other = dynamic_cast<const MifareUltralightAESAccessInfo *>(&ai);
    return other && MifareUltralightAccessInfo::operator==(ai) && *key == *other->key &&
           secureMessaging == other->secureMessaging;
}
}

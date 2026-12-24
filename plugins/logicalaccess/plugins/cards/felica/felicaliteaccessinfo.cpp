/**
 * \file felicaliteaccessinfo.cpp
 * \brief FeliCa Lite and FeliCa Lite-S access informations.
 */

#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/plugins/cards/felica/felicaliteaccessinfo.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>

namespace logicalaccess
{
FeliCaLiteAccessInfo::FeliCaLiteAccessInfo()
    : key(std::make_shared<TripleDESKey>())
{
}

void FeliCaLiteAccessInfo::generateInfos()
{
    key->fromString(generateSimpleKey(TRIPLEDES_KEY_SIZE));
}

std::string FeliCaLiteAccessInfo::getCardType() const
{
    return CHIP_FELICALITE;
}

void FeliCaLiteAccessInfo::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    boost::property_tree::ptree keynode;
    key->serialize(keynode);
    node.add_child("Key", keynode);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void FeliCaLiteAccessInfo::unSerialize(boost::property_tree::ptree &node)
{
    key->unSerialize(node.get_child("Key"), "");
}

std::string FeliCaLiteAccessInfo::getDefaultXmlNodeName() const
{
    return "FeliCaLiteAccessInfo";
}

bool FeliCaLiteAccessInfo::operator==(const AccessInfo &ai) const
{
    const auto other = dynamic_cast<const FeliCaLiteAccessInfo *>(&ai);
    return other && AccessInfo::operator==(ai) && *key == *other->key;
}
}

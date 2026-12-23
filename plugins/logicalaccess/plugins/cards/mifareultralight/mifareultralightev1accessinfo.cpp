/**
 * \file mifareultralightev1accessinfo.cpp
 * \brief Mifare Ultralight EV1 and NTAG21x access informations.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1accessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1chip.hpp>

namespace logicalaccess
{
MifareUltralightEV1AccessInfo::MifareUltralightEV1AccessInfo()
    : password(std::make_shared<MifareUltralightPassword>(MIFAREULTRALIGHT_PASSWORD_SIZE))
    , pack(std::make_shared<MifareUltralightPassword>(MIFAREULTRALIGHT_PACK_SIZE))
{
}

void MifareUltralightEV1AccessInfo::generateInfos()
{
    MifareUltralightAccessInfo::generateInfos();
    password->fromString(generateSimpleKey(MIFAREULTRALIGHT_PASSWORD_SIZE));
    pack->fromString(generateSimpleKey(MIFAREULTRALIGHT_PACK_SIZE));
}

std::string MifareUltralightEV1AccessInfo::getCardType() const
{
    return CHIP_MIFAREULTRALIGHTEV1;
}

void MifareUltralightEV1AccessInfo::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node, passwordNode, packNode;
    MifareUltralightAccessInfo::serialize(node);
    password->serialize(passwordNode);
    node.add_child("Password", passwordNode);
    pack->serialize(packNode);
    node.add_child("PACK", packNode);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void MifareUltralightEV1AccessInfo::unSerialize(boost::property_tree::ptree &node)
{
    MifareUltralightAccessInfo::unSerialize(
        node.get_child(MifareUltralightAccessInfo::getDefaultXmlNodeName()));
    password->unSerialize(node.get_child("Password"), "");
    pack->unSerialize(node.get_child("PACK"), "");
}

std::string MifareUltralightEV1AccessInfo::getDefaultXmlNodeName() const
{
    return "MifareUltralightEV1AccessInfo";
}

bool MifareUltralightEV1AccessInfo::operator==(const AccessInfo &ai) const
{
    const auto *other = dynamic_cast<const MifareUltralightEV1AccessInfo *>(&ai);
    return other && MifareUltralightAccessInfo::operator==(ai) &&
           *password == *other->password && *pack == *other->pack;
}
}

/**
 * \file mifareultralightpassword.cpp
 * \brief Mifare Ultralight EV1 and NTAG21x password.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightpassword.hpp>

namespace logicalaccess
{
void MifareUltralightPassword::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    Key::serialize(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void MifareUltralightPassword::unSerialize(boost::property_tree::ptree &node)
{
    Key::unSerialize(node);
}

std::string MifareUltralightPassword::getDefaultXmlNodeName() const
{
    return "MifareUltralightPassword";
}
}

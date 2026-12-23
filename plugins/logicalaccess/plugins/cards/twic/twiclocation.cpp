/**
 * \file twiclocation.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Location informations for Twic card.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/plugins/cards/twic/twiclocation.hpp>

namespace logicalaccess
{
TwicLocation::TwicLocation()
{
    tag        = 0x00;
    dataObject = 0;
}

TwicLocation::~TwicLocation()
{
}

void TwicLocation::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;

    node.put("DataObject", dataObject);
    node.put("Tag", tag);

    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void TwicLocation::unSerialize(boost::property_tree::ptree &node)
{
    dataObject = node.get_child("DataObject").get_value<uint64_t>();

    const auto tagNode = node.get_child_optional("Tag");
    tag                = tagNode ? tagNode->get_value<unsigned char>() : 0x00;
}

std::string TwicLocation::getDefaultXmlNodeName() const
{
    return "TwicLocation";
}

bool TwicLocation::operator==(const Location &location) const
{
    if (!Location::operator==(location))
        return false;

    if (typeid(location) != typeid(TwicLocation))
        return false;

    const TwicLocation *pxLocation = dynamic_cast<const TwicLocation *>(&location);

    if (!pxLocation)
        return false;

    return (dataObject == pxLocation->dataObject && tag == pxLocation->tag);
}
}
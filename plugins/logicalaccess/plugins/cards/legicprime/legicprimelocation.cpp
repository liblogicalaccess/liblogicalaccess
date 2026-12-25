/**
 * \file legicprimelocation.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Prime location.
 */

#include <logicalaccess/plugins/cards/legicprime/legicprimelocation.hpp>

#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/plugins/cards/legicprime/legicprimechip.hpp>

namespace logicalaccess
{
LegicPrimeLocation::LegicPrimeLocation()
    : segment(1)
    , byte_(0)
{
}

void LegicPrimeLocation::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("Segment", segment);
    node.put("Byte", byte_);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void LegicPrimeLocation::unSerialize(boost::property_tree::ptree &node)
{
    segment = node.get_child("Segment").get_value<unsigned int>();
    byte_   = node.get_child("Byte").get_value<unsigned int>();
}

std::string LegicPrimeLocation::getDefaultXmlNodeName() const
{
    return "LegicPrimeLocation";
}

std::string LegicPrimeLocation::getCardType()
{
    return CHIP_LEGICPRIME;
}

bool LegicPrimeLocation::operator==(const Location &location) const
{
    const auto other = dynamic_cast<const LegicPrimeLocation *>(&location);
    return other && Location::operator==(location) && segment == other->segment &&
           byte_ == other->byte_;
}
}

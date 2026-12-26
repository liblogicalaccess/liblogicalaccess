/**
 * \file calypsolocation.cpp
 * \brief Location in a Calypso card.
 */

#include <logicalaccess/plugins/cards/calypso/calypsolocation.hpp>

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/bufferhelper.hpp>

namespace logicalaccess
{
void CalypsoLocation::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("AID", BufferHelper::getHex(aid));
    node.put("SFI", static_cast<unsigned int>(sfi));
    node.put("Record", static_cast<unsigned int>(record));
    node.put("Offset", offset);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void CalypsoLocation::unSerialize(boost::property_tree::ptree &node)
{
    aid    = BufferHelper::fromHexString(node.get_child("AID").get_value<std::string>());
    sfi    = static_cast<unsigned char>(node.get_child("SFI").get_value<unsigned int>());
    record = static_cast<unsigned char>(node.get_child("Record").get_value<unsigned int>());
    offset = node.get_child("Offset").get_value<unsigned short>();
}

bool CalypsoLocation::operator==(const Location &location) const
{
    const auto *other = dynamic_cast<const CalypsoLocation *>(&location);
    return other && Location::operator==(location) && aid == other->aid &&
           sfi == other->sfi && record == other->record && offset == other->offset;
}
}

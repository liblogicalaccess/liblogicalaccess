/**
 * \file calypsosamkeystorage.cpp
 * \brief Key storage type for keys stored in a Calypso SAM.
 */

#include <logicalaccess/cards/calypsosamkeystorage.hpp>

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
void CalypsoSAMKeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("ContextName", contextName_);
    node.put("KIF", static_cast<unsigned int>(kif_));
    node.put("KVC", static_cast<unsigned int>(kvc_));
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void CalypsoSAMKeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    contextName_ = node.get<std::string>("ContextName", "");
    kif_         = static_cast<unsigned char>(node.get<unsigned int>("KIF", 0));
    kvc_         = static_cast<unsigned char>(node.get<unsigned int>("KVC", 0));
}
}

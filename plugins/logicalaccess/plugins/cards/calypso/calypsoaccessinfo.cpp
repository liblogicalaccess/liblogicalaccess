/**
 * \file calypsoaccessinfo.cpp
 * \brief Calypso access informations.
 */

#include <logicalaccess/plugins/cards/calypso/calypsoaccessinfo.hpp>

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
void CalypsoAccessInfo::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("Level", static_cast<unsigned int>(level));
    if (keyStorage)
        keyStorage->serialize(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void CalypsoAccessInfo::unSerialize(boost::property_tree::ptree &node)
{
    level = static_cast<CalypsoKeyLevel>(node.get_child("Level").get_value<unsigned int>());
    keyStorage.reset();
    const auto storage = std::make_shared<CalypsoSAMKeyStorage>();
    if (auto storageNode = node.get_child_optional(storage->getDefaultXmlNodeName()))
    {
        storage->unSerialize(*storageNode);
        keyStorage = storage;
    }
}

bool CalypsoAccessInfo::operator==(const AccessInfo &ai) const
{
    const auto *other = dynamic_cast<const CalypsoAccessInfo *>(&ai);
    if (!other || !AccessInfo::operator==(ai) || level != other->level ||
        !keyStorage != !other->keyStorage)
        return false;
    return !keyStorage ||
           (keyStorage->getContextName() == other->keyStorage->getContextName() &&
            keyStorage->getKIF() == other->keyStorage->getKIF() &&
            keyStorage->getKVC() == other->keyStorage->getKVC());
}
}

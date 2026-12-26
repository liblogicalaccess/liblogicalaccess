/**
 * \file samkeystorage.cpp
 * \author Maxime C. <maxime@islog.com>
 * \brief SAM key storage.
 */

#include <logicalaccess/cards/samkeystorage.hpp>
#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
SAMKeyStorage::SAMKeyStorage()
{
    d_key_slot = 0x00;
    d_dumpKey  = false;
    d_useOfflineCrypto = false;
    d_is_absolute = true;
}

KeyStorageType SAMKeyStorage::getType() const
{
    return KST_SAM;
}

void SAMKeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("KeySlot", d_key_slot);
    node.put("DumpKey", d_dumpKey);
    node.put("UseOfflineCrypto", d_useOfflineCrypto);
    node.put("IsAbsolute", d_is_absolute);
    node.put("KeyVersion", static_cast<unsigned int>(d_keyVersion));
    node.put("ContextName", d_contextName);

    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void SAMKeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    d_key_slot = node.get_child("KeySlot").get_value<unsigned char>();
    d_dumpKey = node.get<bool>("DumpKey", false);
    d_useOfflineCrypto = node.get<bool>("UseOfflineCrypto", false);
    d_is_absolute = node.get<bool>("IsAbsolute", true);
    d_keyVersion = static_cast<unsigned char>(node.get<unsigned int>("KeyVersion", 0));
    d_contextName = node.get<std::string>("ContextName", "");
}

std::string SAMKeyStorage::getDefaultXmlNodeName() const
{
    return "SAMKeyStorage";
}
}

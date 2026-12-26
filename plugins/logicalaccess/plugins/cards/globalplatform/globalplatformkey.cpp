/**
 * \file globalplatformkey.cpp
 * \brief Management key of a GlobalPlatform card.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformkey.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
GlobalPlatformKey::GlobalPlatformKey(GlobalPlatformKeyType type)
    : type_(type)
{
}

GlobalPlatformKey::GlobalPlatformKey(GlobalPlatformKeyType type, const ByteVector &data)
    : type_(type)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == GlobalPlatformKey::getLength(),
                              LibLogicalAccessException,
                              "The key doesn't have the length of its type.");
    Key::setData(data);
}

GlobalPlatformKey::GlobalPlatformKey(GlobalPlatformKeyType type, const std::string &str)
    : type_(type)
{
    Key::fromString(str);
}

size_t GlobalPlatformKey::getLength() const
{
    switch (type_)
    {
    case GP_KEY_AES192: return 24;
    case GP_KEY_AES256: return 32;
    default: return 16;
    }
}

void GlobalPlatformKey::setKeyType(GlobalPlatformKeyType type)
{
    const auto length = getLength();
    type_             = type;
    if (length != getLength())
        Key::clear();
}

void GlobalPlatformKey::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    Key::serialize(node);
    node.put("KeyType", static_cast<unsigned int>(type_));
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void GlobalPlatformKey::unSerialize(boost::property_tree::ptree &node)
{
    const auto type = node.get_child("KeyType").get_value<unsigned int>();
    EXCEPTION_ASSERT_WITH_LOG(type <= GP_KEY_AES256, LibLogicalAccessException,
                              "Unknown type of GlobalPlatform key.");
    // First, as it gives the length of the key.
    type_ = static_cast<GlobalPlatformKeyType>(type);
    Key::unSerialize(node);
}

std::string GlobalPlatformKey::getDefaultXmlNodeName() const
{
    return "GlobalPlatformKey";
}

GlobalPlatformKeySet GlobalPlatformKeySet::getTestKeys(GlobalPlatformKeyType type)
{
    ByteVector value(GlobalPlatformKey(type).getLength());
    EXCEPTION_ASSERT_WITH_LOG(value.size() == 16, LibLogicalAccessException,
                              "The public test keys have 16 bytes.");
    for (size_t i = 0; i < value.size(); ++i)
        value[i] = static_cast<unsigned char>(0x40 + i);

    GlobalPlatformKeySet keys;
    keys.enc = std::make_shared<GlobalPlatformKey>(type, value);
    keys.mac = std::make_shared<GlobalPlatformKey>(type, value);
    keys.dek = std::make_shared<GlobalPlatformKey>(type, value);
    return keys;
}
}

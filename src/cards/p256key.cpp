/**
 * \file p256key.cpp
 * \brief Private key of the P-256 elliptic curve.
 */

#include <logicalaccess/cards/p256key.hpp>

#include <logicalaccess/bufferhelper.hpp>

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
P256Key::P256Key()
{
    Key::clear();
}

P256Key::P256Key(const ByteVector &data)
{
    Key::setData(data);
}

P256Key::P256Key(const std::string &str)
{
    Key::fromString(str);
}

void P256Key::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    Key::serialize(node);
    if (!publicKey_.empty())
        node.put("PublicKey", BufferHelper::getHex(publicKey_));
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void P256Key::unSerialize(boost::property_tree::ptree &node)
{
    Key::unSerialize(node);
    const auto publicKey = node.get_child_optional("PublicKey");
    publicKey_ = publicKey
                     ? BufferHelper::fromHexString(publicKey->get_value<std::string>())
                     : ByteVector();
}

std::string P256Key::getDefaultXmlNodeName() const
{
    return "P256Key";
}
}

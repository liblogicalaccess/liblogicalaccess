/**
 * \file mifareplussl3accessinfo.cpp
 * \brief Access information for a MifarePlus sector in security level 3.
 */

#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3accessinfo.hpp>

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
MifarePlusSL3AccessInfo::MifarePlusSL3AccessInfo()
    : keyA(std::make_shared<AES128Key>(ByteVector(AES128_KEY_SIZE, 0xFF)))
    , keyB(std::make_shared<AES128Key>())
    , gpb(0x00)
{
    sab.setTransportConfiguration();
}

void MifarePlusSL3AccessInfo::generateInfos()
{
    keyA->fromString(generateSimpleKey(AES128_KEY_SIZE));
    keyB->fromString(generateSimpleKey(AES128_KEY_SIZE));
    sab.setAReadBWriteConfiguration();
}

std::string MifarePlusSL3AccessInfo::getCardType() const
{
    return "MifarePlusSL3";
}

void MifarePlusSL3AccessInfo::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;

    boost::property_tree::ptree ka;
    keyA->serialize(ka);
    node.add_child("KeyA", ka);
    boost::property_tree::ptree kb;
    keyB->serialize(kb);
    node.add_child("KeyB", kb);
    node.put("SectorAccessBits", BufferHelper::getHex(sab.toArray()));
    node.put("GPB", static_cast<unsigned int>(gpb));

    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void MifarePlusSL3AccessInfo::unSerialize(boost::property_tree::ptree &node)
{
    keyA->unSerialize(node.get_child("KeyA"), "");
    keyB->unSerialize(node.get_child("KeyB"), "");
    EXCEPTION_ASSERT_WITH_LOG(
        sab.fromArray(BufferHelper::fromHexString(
            node.get_child("SectorAccessBits").get_value<std::string>())),
        std::invalid_argument, "The sector access bits are not valid.");
    gpb = static_cast<unsigned char>(node.get_child("GPB").get_value<unsigned int>());
}

std::string MifarePlusSL3AccessInfo::getDefaultXmlNodeName() const
{
    return "MifarePlusSL3AccessInfo";
}

bool MifarePlusSL3AccessInfo::operator==(const AccessInfo &ai) const
{
    const auto *other = dynamic_cast<const MifarePlusSL3AccessInfo *>(&ai);
    return other != nullptr && AccessInfo::operator==(ai) &&
           keyA->getData() == other->keyA->getData() &&
           keyB->getData() == other->keyB->getData() && sab.toArray() == other->sab.toArray() &&
           gpb == other->gpb;
}
}

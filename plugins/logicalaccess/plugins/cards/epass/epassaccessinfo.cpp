#include <logicalaccess/plugins/cards/epass/epassaccessinfo.hpp>
#include <boost/property_tree/ptree.hpp>

using namespace logicalaccess;


void EPassAccessInfo::generateInfos()
{
    // wtf is this?
}

std::string EPassAccessInfo::getCardType() const
{
    return "EPass";
}

void EPassAccessInfo::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;

    node.add("mrz", mrz_);
    node.add("can", can_);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void EPassAccessInfo::unSerialize(boost::property_tree::ptree &node)
{
    mrz_ = node.get<std::string>("mrz", "");
    can_ = node.get<std::string>("can", "");
}

bool EPassAccessInfo::operator==(const AccessInfo &ai) const
{
    const auto *other = dynamic_cast<const EPassAccessInfo *>(&ai);
    return other != nullptr && AccessInfo::operator==(ai) && mrz_ == other->mrz_ &&
           can_ == other->can_;
}

std::string EPassAccessInfo::getDefaultXmlNodeName() const
{
    return "EPassAccessInfo";
}

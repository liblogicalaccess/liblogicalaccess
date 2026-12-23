/**
 * \file cps3location.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Location informations for CPS3 card.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3location.hpp>

namespace logicalaccess
{
CPS3Location::CPS3Location()
    : directory(CPS3_DF_MASTER)
    , fileid(0)
{
}

CPS3Location::~CPS3Location()
{
}

void CPS3Location::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;

    node.put("Directory", directory);
    node.put("FileID", fileid);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void CPS3Location::unSerialize(boost::property_tree::ptree &node)
{
    // Locations used to be saved empty.
    directory = node.get<unsigned short>("Directory", CPS3_DF_MASTER);
    fileid    = node.get<unsigned short>("FileID", 0);
}

std::string CPS3Location::getDefaultXmlNodeName() const
{
    return "CPS3Location";
}

bool CPS3Location::operator==(const Location &location) const
{
    if (!Location::operator==(location))
        return false;

    if (typeid(location) != typeid(CPS3Location))
        return false;

    const CPS3Location *pxLocation = dynamic_cast<const CPS3Location *>(&location);

    if (!pxLocation)
        return false;

    return directory == pxLocation->directory && fileid == pxLocation->fileid;
}
}
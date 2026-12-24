/**
 * \file computeddatafield.cpp
 * \brief Base class of the data fields calculated from the bits of other fields.
 */

#include <logicalaccess/services/accesscontrol/formats/customformat/computeddatafield.hpp>

#include <boost/property_tree/ptree.hpp>

#include <algorithm>

namespace logicalaccess
{
void ComputedDataField::setBitsUsePositions(std::vector<unsigned int> positions)
{
    d_bitsUsePositions = positions;
}

std::vector<unsigned int> ComputedDataField::getBitsUsePositions() const
{
    return d_bitsUsePositions;
}

bool ComputedDataField::checkFieldDependecy(std::shared_ptr<DataField> field)
{
    return std::any_of(d_bitsUsePositions.begin(), d_bitsUsePositions.end(),
                       [&field](unsigned int position) {
                           return position >= field->getPosition() &&
                                  position < field->getPosition() + field->getDataLength();
                       });
}

void ComputedDataField::serializeBitsUsePositions(boost::property_tree::ptree &node) const
{
    boost::property_tree::ptree bnode;
    for (const auto position : d_bitsUsePositions)
        bnode.add("Bit", position);
    node.add_child("BitsPositions", bnode);
}

void ComputedDataField::unSerializeBitsUsePositions(const boost::property_tree::ptree &node)
{
    d_bitsUsePositions.clear();
    for (const auto &bit : node.get_child("BitsPositions"))
        d_bitsUsePositions.push_back(bit.second.get_value<unsigned int>());
}
}

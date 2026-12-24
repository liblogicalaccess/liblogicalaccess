/**
 * \file computeddatafield.hpp
 * \brief Base class of the data fields calculated from the bits of other fields.
 */

#ifndef LOGICALACCESS_COMPUTEDDATAFIELD_HPP
#define LOGICALACCESS_COMPUTEDDATAFIELD_HPP

#include <logicalaccess/services/accesscontrol/formats/customformat/datafield.hpp>

#include <vector>

namespace logicalaccess
{
/**
 * \brief A data field calculated from the bits of other fields, like a parity or a checksum.
 */
class LLA_CORE_API ComputedDataField : public DataField
{
  public:
    /**
     * \brief Set the positions of the bits used by the calculation.
     * \param positions The bits positions, in the order they are used.
     */
    void setBitsUsePositions(std::vector<unsigned int> positions);

    /**
     * \brief Get the positions of the bits used by the calculation.
     * \return The bits positions.
     */
    std::vector<unsigned int> getBitsUsePositions() const;

    /**
     * \brief Check the field dependecy with another one.
     * \param field The field to check with.
     * \return True if this field is calculated from bits of the other field, false otherwise.
     */
    virtual bool checkFieldDependecy(std::shared_ptr<DataField> field);

  protected:
    /**
     * \brief Write the bits positions to the XML node of the field.
     */
    void serializeBitsUsePositions(boost::property_tree::ptree &node) const;

    /**
     * \brief Read the bits positions from the XML node of the field.
     */
    void unSerializeBitsUsePositions(const boost::property_tree::ptree &node);

    std::vector<unsigned int> d_bitsUsePositions;
};
}

#endif /* LOGICALACCESS_COMPUTEDDATAFIELD_HPP */

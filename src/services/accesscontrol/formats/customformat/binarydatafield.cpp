/**
 * \file binarydatafield.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Binary Data field.
 */

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/services/accesscontrol/encodings/bigendiandatarepresentation.hpp>
#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/services/accesscontrol/formats/customformat/binarydatafield.hpp>
#include <iomanip>
#include <sstream>
#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
namespace
{
/// Bytes separated by spaces: "01 02 ab"
std::string toString(const ByteVector &data)
{
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < data.size(); ++i)
        oss << (i ? " " : "") << std::setw(2) << static_cast<unsigned int>(data[i]);
    return oss.str();
}

/// A space after the last byte is accepted: older versions wrote one.
ByteVector fromString(const std::string &str)
{
    ByteVector data;
    std::istringstream iss(str);
    unsigned int byte;
    while (iss >> std::hex >> byte)
        data.push_back(static_cast<unsigned char>(byte));
    return data;
}
}

BinaryDataField::BinaryDataField()
    : ValueDataField()
{
    d_length  = 0;
    d_padding = 0x00;
}

BinaryDataField::~BinaryDataField()
{
}

void BinaryDataField::setValue(ByteVector value)
{
    d_value = value;
}

ByteVector BinaryDataField::getValue() const
{
    return d_value;
}

void BinaryDataField::setPaddingChar(unsigned char padding)
{
    d_padding = padding;
}

unsigned char BinaryDataField::getPaddingChar() const
{
    return d_padding;
}

BitsetStream BinaryDataField::getLinearData(const BitsetStream &) const
{
    unsigned int fieldDataLengthBytes = (d_length + 7) / 8;
    const ByteVector &tmp = d_value;

    BitsetStream paddedBuffer(d_padding, fieldDataLengthBytes);
    unsigned int copyValueLength = static_cast<unsigned int>(tmp.size()) * 8 > d_length
                                       ? d_length
                                       : static_cast<unsigned int>(tmp.size()) * 8;
    paddedBuffer.writeAt(0, tmp, 0, copyValueLength);

    BitsetStream dataTmp;
    convertBinaryData(paddedBuffer, d_length, dataTmp);

    return dataTmp;
}

void BinaryDataField::setLinearData(const ByteVector &data)
{
    BitsetStream _data;
    _data.concat(data);

    if (_data.getBitSize() < (d_length + getPosition()))
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The data length is too short.");
    }

    BitsetStream paddedBuffer;

    paddedBuffer.concat(revertBinaryData(_data, getPosition(), d_length));

    d_value = paddedBuffer.getData();
}

bool BinaryDataField::checkSkeleton(std::shared_ptr<DataField> field) const
{
    bool ret = false;
    if (field)
    {
        std::shared_ptr<BinaryDataField> pField =
            std::dynamic_pointer_cast<BinaryDataField>(field);
        if (pField)
        {
            ret = (pField->getDataLength() == getDataLength() &&
                   pField->getPaddingChar() == getPaddingChar() &&
                   pField->getPosition() == getPosition() &&
                   (pField->getIsFixedField() || getValue().size() == 0 ||
                    pField->getValue() == getValue()));
        }
    }

    return ret;
}

void BinaryDataField::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;

    ValueDataField::serialize(node);
    node.put("Value", toString(d_value));
    node.put("Padding", d_padding);

    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void BinaryDataField::unSerialize(boost::property_tree::ptree &node)
{
    ValueDataField::unSerialize(node);
    d_value   = fromString(node.get_child("Value").get_value<std::string>());
    d_padding = node.get_child("Padding").get_value<unsigned char>();
}

std::string BinaryDataField::getDefaultXmlNodeName() const
{
    return "BinaryDataField";
}
}

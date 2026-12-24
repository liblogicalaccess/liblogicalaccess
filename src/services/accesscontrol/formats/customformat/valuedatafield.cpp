/**
 * \file valuedatafield.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Value Data field.
 */

#include <logicalaccess/services/accesscontrol/formats/customformat/valuedatafield.hpp>
#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/services/accesscontrol/encodings/bigendiandatarepresentation.hpp>
#include <logicalaccess/services/accesscontrol/encodings/binarydatatype.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <algorithm>

#include <cstring>
#include <stdlib.h>
#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
ValueDataField::ValueDataField()
    : DataField()
{
    d_isFixedField = false;
    d_isIdentifier = false;
    d_dataRepresentation.reset(new BigEndianDataRepresentation());
    d_dataType.reset(new BinaryDataType());
}

ValueDataField::~ValueDataField()
{
}

void ValueDataField::setDataLength(unsigned int length)
{
    d_length = length;
}

std::shared_ptr<DataRepresentation> ValueDataField::getDataRepresentation() const
{
    return d_dataRepresentation;
}

void ValueDataField::setDataRepresentation(std::shared_ptr<DataRepresentation> &encoding)
{
    d_dataRepresentation = encoding;
}

std::shared_ptr<DataType> ValueDataField::getDataType() const
{
    return d_dataType;
}

void ValueDataField::setDataType(const std::shared_ptr<DataType> &encoding)
{
    d_dataType = encoding;
}

void ValueDataField::setIsFixedField(bool isFixed)
{
    d_isFixedField = isFixed;
}

bool ValueDataField::getIsFixedField() const
{
    return d_isFixedField;
}

void ValueDataField::setIsIdentifier(bool isIdentifier)
{
    d_isIdentifier = isIdentifier;
}

bool ValueDataField::getIsIdentifier() const
{
    return d_isIdentifier;
}

namespace
{
/// Binary numbers with the lowest byte first and a last byte which isn't complete.
/// BinaryDataType aligns the bits for the highest byte first: they can't be cut after it.
bool isPartialLowestByteFirst(const DataType &type, const DataRepresentation &representation,
                              unsigned int fieldlen)
{
    return type.getType() == ET_BINARY && representation.getType() != ET_BIGENDIAN &&
           fieldlen % 8 != 0;
}

/// An odd number of BCD digits: once padded to whole bytes, there is one digit too many.
bool isOddDigitCount(const DataType &type, unsigned int fieldlen)
{
    return type.getType() == ET_BCDNIBBLE && fieldlen % 8 == 4 &&
           type.getLeftParityType() == PT_NONE && type.getRightParityType() == PT_NONE;
}

/// Reverse the order of the bytes. The incomplete byte, which is the last one of the
/// value, is the first one once swapped.
BitsetStream swapPartialBytes(const BitsetStream &data, unsigned int fieldlen, bool swapped)
{
    const ByteVector bytes     = data.getData();
    const unsigned int partial = fieldlen % 8;
    const unsigned int first   = swapped ? partial : 0;
    BitsetStream result;
    if (!swapped)
        result.concat(bytes, fieldlen - partial, partial);
    for (unsigned int i = fieldlen / 8; i > 0; --i)
        result.concat(bytes, first + (i - 1) * 8, 8);
    if (swapped)
        result.concat(bytes, 0, partial);
    return result;
}
}

void ValueDataField::convertNumericData(BitsetStream &data, unsigned long long field,
                                        unsigned int fieldlen) const
{
    const BitsetStream convertedDataTypeData = d_dataType->convert(field, fieldlen);
    if (isPartialLowestByteFirst(*d_dataType, *d_dataRepresentation, fieldlen))
    {
        for (unsigned int done = 0; done < fieldlen; done += 8)
        {
            const unsigned int length = (std::min)(8u, fieldlen - done);
            unsigned char byte = static_cast<unsigned char>(field >> done);
            if (d_dataType->getBitDataRepresentationType() == ET_LITTLEENDIAN)
                byte = DataType::invertBitSex(byte, length);
            data.append(byte, 8 - length, length);
        }
        return;
    }
    if (isOddDigitCount(*d_dataType, fieldlen) &&
        d_dataRepresentation->getType() == ET_BIGENDIAN)
    {
        data.concat(swapPartialBytes(convertedDataTypeData, fieldlen, false));
        return;
    }

    BitsetStream bitConvertNum =
        d_dataRepresentation->convertNumeric(convertedDataTypeData);

    int divider = d_dataType->getBitDataSize();
    if (divider == 0)
      divider = 1;
    const auto extraBitsParity = ((d_dataType->getLeftParityType() != PT_NONE) +
                                  (d_dataType->getRightParityType() != PT_NONE)) *
                                 (fieldlen / divider);
    data.concat(bitConvertNum.getData(), 0, fieldlen + extraBitsParity);
}

void ValueDataField::convertBinaryData(const BitsetStream &data,
                                       unsigned int fieldlen,
                                       BitsetStream &convertedData) const
{
    if (d_dataRepresentation->getType() == ET_LITTLEENDIAN && fieldlen % 8 != 0)
    {
        convertedData.concat(swapPartialBytes(data, fieldlen, false));
        return;
    }

    BitsetStream convertedDataRepresentationData =
        d_dataRepresentation->convertBinary(data);
    // The data is padded to whole bytes: the field may be shorter.
    convertedData.concat(convertedDataRepresentationData.getData(), 0,
                         (std::min)(d_dataRepresentation->convertLength(fieldlen),
                                  convertedDataRepresentationData.getBitSize()));
}

unsigned long long ValueDataField::revertNumericData(const BitsetStream &data,
                                                     unsigned int pos,
                                                     unsigned int fieldlen) const
{
    unsigned long long ret = 0;


    BitsetStream extractData = BitHelper::extract(data, pos, fieldlen);

    if (extractData.getBitSize() > 0 &&
        isPartialLowestByteFirst(*d_dataType, *d_dataRepresentation, fieldlen))
    {
        EXCEPTION_ASSERT_WITH_LOG(fieldlen <= sizeof(ret) * 8, LibLogicalAccessException,
                                  "A binary number cannot have more than 64 bits.");
        const ByteVector bytes = extractData.getData();
        for (unsigned int done = 0; done < fieldlen; done += 8)
        {
            const unsigned int length = (std::min)(8u, fieldlen - done);
            unsigned char byte = static_cast<unsigned char>(bytes[done / 8] >> (8 - length));
            if (d_dataType->getBitDataRepresentationType() == ET_LITTLEENDIAN)
                byte = DataType::invertBitSex(byte, length);
            ret |= static_cast<unsigned long long>(byte) << done;
        }
        return ret;
    }
    if (extractData.getBitSize() > 0 && isOddDigitCount(*d_dataType, fieldlen))
    {
        BitsetStream digits = d_dataRepresentation->getType() == ET_BIGENDIAN
                                  ? swapPartialBytes(extractData, fieldlen, true)
                                  : extractData;
        return d_dataType->revert(digits, fieldlen);
    }

    if (extractData.getBitSize() > 0)
    {
        BitsetStream revertedData = d_dataRepresentation->revertNumeric(extractData);
        if (revertedData.getBitSize() > 0)
        {
            ret = d_dataType->revert(revertedData, fieldlen);
        }
    }
    return ret;
}

BitsetStream ValueDataField::revertBinaryData(const BitsetStream &data, unsigned int pos,
                                              unsigned int fieldlen) const
{
    BitsetStream revertedData;
    BitsetStream extractData = BitHelper::extract(data, pos, fieldlen);
    if (extractData.getBitSize() > 0)
    {
        if (d_dataRepresentation->getType() == ET_LITTLEENDIAN && fieldlen % 8 != 0)
            return swapPartialBytes(extractData, fieldlen, true);
        return d_dataRepresentation->revertBinary(extractData);
    }

    return revertedData;
}

void ValueDataField::serialize(boost::property_tree::ptree &node)
{
    DataField::serialize(node);
    node.put("IsFixedField", d_isFixedField);
    node.put("IsIdentifier", d_isIdentifier);
    node.put("DataRepresentation", d_dataRepresentation->getType());
    node.put("DataType", d_dataType->getType());
    node.put("Length", d_length);
}

void ValueDataField::unSerialize(boost::property_tree::ptree &node)
{
    DataField::unSerialize(node);
    d_isFixedField = node.get_child("IsFixedField").get_value<bool>();
    d_isIdentifier = node.get_child("IsIdentifier").get_value<bool>();
    d_dataRepresentation.reset(
        DataRepresentation::getByEncodingType(static_cast<EncodingType>(
            node.get_child("DataRepresentation").get_value<unsigned int>())));
    d_dataType.reset(DataType::getByEncodingType(
        static_cast<EncodingType>(node.get_child("DataType").get_value<unsigned int>())));
    d_length = node.get_child("Length").get_value<unsigned int>();
}
}

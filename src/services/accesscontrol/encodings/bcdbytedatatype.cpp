/**
 * \file bcdbytedatatype.cpp
 * \author Arnaud H <arnaud-dev@islog.com>, Maxime C. <maxime@leosac.com>
 * \brief BCD Byte Data Type.
 */

#include <logicalaccess/services/accesscontrol/encodings/bcdbytedatatype.hpp>

#include <cstring>

namespace logicalaccess
{
BCDByteDataType::BCDByteDataType()
    : DataType()
{
}

BCDByteDataType::~BCDByteDataType()
{
}

std::string BCDByteDataType::getName() const
{
    return std::string("BCD-Byte");
}

EncodingType BCDByteDataType::getType() const
{
    return ET_BCDBYTE;
}

BitsetStream BCDByteDataType::convert(unsigned long long data,
                                      unsigned int dataLengthBits)
{

    // One digit per byte, the most significant first.
    ByteVector digits((dataLengthBits + 7) / 8);
    for (auto digit = digits.rbegin(); digit != digits.rend(); ++digit)
    {
        *digit = static_cast<unsigned char>(data % 10);
        data /= 10;
        if (d_bitDataRepresentationType == ET_LITTLEENDIAN)
            *digit = DataType::invertBitSex(*digit);
    }

    BitsetStream buf;
    buf.concat(digits);
    return DataType::addParity(d_leftParityType, d_rightParityType, 8, buf);
}

unsigned long long BCDByteDataType::revert(BitsetStream &data,
                                           unsigned int dataLengthBits)
{
    unsigned long long ret = 0;

    if (data.getByteSize() > 0)
    {
        BitsetStream tmpswb =
            DataType::removeParity(d_leftParityType, d_rightParityType, 8, data);

        for (unsigned char digit : tmpswb.getData())
        {
            if (d_bitDataRepresentationType == ET_LITTLEENDIAN)
                digit = DataType::invertBitSex(digit);
            ret = ret * 10 + digit;
        }
    }

    return ret;
}
}
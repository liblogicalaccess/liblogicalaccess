/**
 * \file binarydatatype.cpp
 * \author Arnaud H <arnaud-dev@islog.com>, Maxime C. <maxime@leosac.com>
 * \brief Binary Data Type.
 */

#include <logicalaccess/services/accesscontrol/encodings/binarydatatype.hpp>
#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <cstring>

namespace logicalaccess
{
namespace
{
/// Reverse the bits of each byte. The highest byte may be incomplete: only the bits of
/// the number are reversed, so that they stay in the field.
unsigned long long invertBits(unsigned long long value, unsigned int dataLengthBits)
{
    unsigned long long ret = 0;
    for (unsigned int done = 0; done < dataLengthBits; done += 8)
    {
        const unsigned int length = (std::min)(8u, dataLengthBits - done);
        ret |= static_cast<unsigned long long>(DataType::invertBitSex(
                   static_cast<unsigned char>(value >> done), length))
               << done;
    }
    return ret;
}
}

BinaryDataType::BinaryDataType()
    : DataType()
{
}

BinaryDataType::~BinaryDataType()
{
}

std::string BinaryDataType::getName() const
{
    return std::string("Binary");
}

EncodingType BinaryDataType::getType() const
{
    return ET_BINARY;
}

BitsetStream BinaryDataType::convert(unsigned long long data, unsigned int dataLengthBits)
{
    EXCEPTION_ASSERT_WITH_LOG(dataLengthBits <= sizeof(data) * 8, LibLogicalAccessException,
                              "A binary number cannot have more than 64 bits.");

    if (d_bitDataRepresentationType == ET_LITTLEENDIAN)
        data = invertBits(data, dataLengthBits);

    BitsetStream tmpdata;
    ByteVector tmpvdata;
    size_t datalengthBytes = (dataLengthBits + 7) / 8;
    tmpvdata.assign(reinterpret_cast<uint8_t *>(&data),
                    reinterpret_cast<uint8_t *>(&data) + datalengthBytes);
    tmpdata.concat(tmpvdata);

    BitsetStream tmpswb = BitHelper::align(tmpdata, dataLengthBits);
    BitsetStream dataConverted =
        DataType::addParity(d_leftParityType, d_rightParityType, 8, tmpswb);

    return dataConverted;
}

unsigned long long BinaryDataType::revert(BitsetStream &data, unsigned int dataLengthBits)
{
    unsigned long long ret = 0;

    EXCEPTION_ASSERT_WITH_LOG(dataLengthBits <= sizeof(ret) * 8, LibLogicalAccessException,
                              "A binary number cannot have more than 64 bits.");

    if (data.getByteSize() > 0)
    {
        BitsetStream tmpswb =
            DataType::removeParity(d_leftParityType, d_rightParityType, 8, data);

        BitsetStream linedData = BitHelper::revert(tmpswb, dataLengthBits);

        int i = 0;
        // Without the parity bits, there may be fewer bytes than in data.
        const int byteSize = static_cast<int>(linedData.getByteSize());
        Alg(byteSize, &i);

        for (long long n = (static_cast<long long>(byteSize) - 1) * 8; n >= 0; n -= 8)
        {
            Alg(&i);
            ret |= (static_cast<unsigned long long>(linedData.getData()[i]) & 0xff) << n;
        }

        if (d_bitDataRepresentationType == ET_LITTLEENDIAN)
            ret = invertBits(ret, dataLengthBits);
    }
    return ret;
}

void BinaryDataType::Alg(int s, int *i)
{
#if __BYTE_ORDER == __LITTLE_ENDIAN

    *i = s;

#else

    *i = -1;

#endif
}

void BinaryDataType::Alg(int *i)
{
#if __BYTE_ORDER == __LITTLE_ENDIAN

    --(*i);

#else

    ++(*i);

#endif
}
}
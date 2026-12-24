/**
 * \file checksumdatafield.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Checksum Data field.
 */

#include <logicalaccess/services/accesscontrol/formats/customformat/checksumdatafield.hpp>
#include <logicalaccess/services/accesscontrol/encodings/bigendiandatarepresentation.hpp>
#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/myexception.hpp>

#include <boost/crc.hpp>
#include <boost/property_tree/ptree.hpp>

#include <functional>
#include <numeric>

namespace logicalaccess
{
namespace
{
/// The checksum of the data, most significant byte first.
template <typename Crc>
ByteVector crc(const ByteVector &data)
{
    Crc crc;
    crc.process_bytes(data.data(), data.size());
    ByteVector result;
    for (int shift = static_cast<int>(Crc::bit_count) - 8; shift >= 0; shift -= 8)
        result.push_back(static_cast<unsigned char>(crc.checksum() >> shift));
    return result;
}

ByteVector calculate(ChecksumType type, const ByteVector &data)
{
    switch (type)
    {
    case CHECKSUM_XOR:
        return {std::accumulate(data.begin(), data.end(), static_cast<unsigned char>(0),
                                [](unsigned char a, unsigned char b) {
                                    return static_cast<unsigned char>(a ^ b);
                                })};
    case CHECKSUM_SUM:
        return {std::accumulate(data.begin(), data.end(), static_cast<unsigned char>(0),
                                [](unsigned char a, unsigned char b) {
                                    return static_cast<unsigned char>(a + b);
                                })};
    case CHECKSUM_CRC8: return crc<boost::crc_optimal<8, 0x07, 0, 0, false, false>>(data);
    case CHECKSUM_CRC16: return crc<boost::crc_optimal<16, 0x8005, 0, 0, true, true>>(data);
    case CHECKSUM_CRC_CCITT:
        return crc<boost::crc_optimal<16, 0x1021, 0xFFFF, 0, false, false>>(data);
    case CHECKSUM_CRC_A:
        return crc<boost::crc_optimal<16, 0x1021, 0xC6C6, 0, true, true>>(data);
    case CHECKSUM_CRC_B:
        return crc<boost::crc_optimal<16, 0x1021, 0xFFFF, 0xFFFF, true, true>>(data);
    case CHECKSUM_CRC32: return crc<boost::crc_32_type>(data);
    case CHECKSUM_MD5: return openssl::MD5Hash(data);
    case CHECKSUM_SHA1: return openssl::SHA1Hash(data);
    case CHECKSUM_SHA256: return openssl::SHA256Hash(data);
    case CHECKSUM_SHA512: return openssl::SHA512Hash(data);
    }
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unknown checksum type.");
}
}

ChecksumDataField::ChecksumDataField(ChecksumType type)
    : d_dataRepresentation(std::make_shared<BigEndianDataRepresentation>())
{
    setChecksumType(type);
}

ChecksumDataField::~ChecksumDataField()
{
}

void ChecksumDataField::setChecksumType(ChecksumType type)
{
    // Throws when the type is unknown.
    d_length       = static_cast<unsigned int>(calculate(type, ByteVector()).size()) * 8;
    d_checksumType = type;
}

ChecksumType ChecksumDataField::getChecksumType() const
{
    return d_checksumType;
}

void ChecksumDataField::setDataRepresentation(
    const std::shared_ptr<DataRepresentation> &encoding)
{
    EXCEPTION_ASSERT_WITH_LOG(encoding, LibLogicalAccessException,
                              "The data representation is missing.");
    d_dataRepresentation = encoding;
}

std::shared_ptr<DataRepresentation> ChecksumDataField::getDataRepresentation() const
{
    return d_dataRepresentation;
}

bool ChecksumDataField::checkFieldDependecy(std::shared_ptr<DataField> field)
{
    if (d_bitsUsePositions.empty())
        return field->getPosition() < getPosition();
    return ComputedDataField::checkFieldDependecy(field);
}

ByteVector ChecksumDataField::getCoveredData(const BitsetStream &data) const
{
    std::vector<unsigned int> positions = d_bitsUsePositions;
    if (positions.empty())
    {
        EXCEPTION_ASSERT_WITH_LOG(getPosition() <= data.getBitSize(),
                                  LibLogicalAccessException,
                                  "The checksum " + getName() +
                                      " needs a position, or the bits to use.");
        positions.resize(getPosition());
        std::iota(positions.begin(), positions.end(), 0);
    }

    const ByteVector bytes = data.getData();
    ByteVector covered((positions.size() + 7) / 8);
    for (size_t i = 0; i < positions.size(); ++i)
    {
        const unsigned int position = positions[i];
        EXCEPTION_ASSERT_WITH_LOG(position < data.getBitSize(), LibLogicalAccessException,
                                  "The data length is too short.");
        const bool ownBit =
            position >= getPosition() && position - getPosition() < getDataLength();
        if (!ownBit && (bytes[position / 8] >> (7 - position % 8)) & 0x01)
            covered[i / 8] |= static_cast<unsigned char>(0x80 >> (i % 8));
    }
    return covered;
}

BitsetStream ChecksumDataField::getLinearData(const BitsetStream &data) const
{
    BitsetStream checksum;
    checksum.concat(calculate(d_checksumType, getCoveredData(data)));
    return d_dataRepresentation->convertBinary(checksum);
}

void ChecksumDataField::setLinearData(const ByteVector &data)
{
    BitsetStream _data;
    _data.concat(data);

    if (_data.getBitSize() < getDataLength() ||
        _data.getBitSize() - getDataLength() < getPosition())
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The data length is too short.");
    }

    BitsetStream current;
    current.concat(data, getPosition(), getDataLength());
    if (current.getData() != getLinearData(_data).getData())
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The checksum " + getName() + " doesn't match.");
    }
}

bool ChecksumDataField::checkSkeleton(std::shared_ptr<DataField> field) const
{
    const auto other = std::dynamic_pointer_cast<ChecksumDataField>(field);
    return other && other->getPosition() == getPosition() &&
           other->getChecksumType() == getChecksumType() &&
           other->getDataRepresentation()->getType() == getDataRepresentation()->getType() &&
           other->getBitsUsePositions() == getBitsUsePositions();
}

void ChecksumDataField::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;

    DataField::serialize(node);
    node.put("ChecksumType", d_checksumType);
    node.put("DataRepresentation", d_dataRepresentation->getType());
    serializeBitsUsePositions(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void ChecksumDataField::unSerialize(boost::property_tree::ptree &node)
{
    DataField::unSerialize(node);
    setChecksumType(
        static_cast<ChecksumType>(node.get_child("ChecksumType").get_value<unsigned int>()));
    setDataRepresentation(std::shared_ptr<DataRepresentation>(
        DataRepresentation::getByEncodingType(static_cast<EncodingType>(
            node.get_child("DataRepresentation").get_value<unsigned int>()))));
    unSerializeBitsUsePositions(node);
}

std::string ChecksumDataField::getDefaultXmlNodeName() const
{
    return "ChecksumDataField";
}
}

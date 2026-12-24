/**
 * \file checksumdatafield.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Checksum data field. The checksum is calculated using other fields.
 */

#ifndef LOGICALACCESS_CHECKSUMDATAFIELD_HPP
#define LOGICALACCESS_CHECKSUMDATAFIELD_HPP

#include <logicalaccess/services/accesscontrol/formats/customformat/computeddatafield.hpp>
#include <logicalaccess/services/accesscontrol/encodings/datarepresentation.hpp>

namespace logicalaccess
{
/**
 * \brief The checksum algorithms. The values are saved in XML: don't change them.
 *
 * "check" is the checksum of the ASCII string "123456789".
 */
typedef enum {
    CHECKSUM_XOR       = 0x00, /**< XOR of all the bytes, 8 bits (LRC). check 0x31 */
    CHECKSUM_SUM       = 0x01, /**< Sum of all the bytes modulo 256, 8 bits. check 0xDD */
    CHECKSUM_CRC8      = 0x02, /**< CRC-8, polynomial 0x07. check 0xF4 */
    CHECKSUM_CRC16     = 0x03, /**< CRC-16/ARC, polynomial 0x8005. check 0xBB3D */
    CHECKSUM_CRC_CCITT = 0x04, /**< CRC-16/CCITT-FALSE, polynomial 0x1021. check 0x29B1 */
    CHECKSUM_CRC_A     = 0x05, /**< ISO 14443-3 type A. check 0xBF05 */
    CHECKSUM_CRC_B     = 0x06, /**< ISO 14443-3 type B, ISO 15693. check 0x906E */
    CHECKSUM_CRC32     = 0x07, /**< CRC-32 (zip, Ethernet). check 0xCBF43926 */
    CHECKSUM_MD5       = 0x08, /**< MD5, 128 bits */
    CHECKSUM_SHA1      = 0x09, /**< SHA-1, 160 bits */
    CHECKSUM_SHA256    = 0x0A, /**< SHA-256, 256 bits */
    CHECKSUM_SHA512    = 0x0B  /**< SHA-512, 512 bits */
} ChecksumType;

/**
 * \brief A checksum data field.
 *
 * The checksum is calculated when the format is written, and checked when it is read. It detects
 * errors, it doesn't protect from a voluntary change: anybody can calculate it.
 *
 * Without bits positions, it covers all the bits before the field. The bits of the field itself
 * count as 0. When the number of bits isn't a multiple of 8, 0 bits complete the last byte.
 */
class LLA_CORE_API ChecksumDataField : public ComputedDataField
{
  public:
    /**
     * \brief Constructor. CRC-32 by default.
     */
    explicit ChecksumDataField(ChecksumType type = CHECKSUM_CRC32);

    /**
     * \brief Destructor.
     */
    virtual ~ChecksumDataField();

    /**
     * \brief Get the field type.
     * \return The field type.
     */
    DataFieldType getDFType() const override
    {
        return DFT_CHECKSUM;
    }

    /**
     * \brief Set the checksum algorithm, which also sets the field length.
     * \param type The checksum algorithm.
     */
    void setChecksumType(ChecksumType type);

    /**
     * \brief Get the checksum algorithm.
     * \return The checksum algorithm.
     */
    ChecksumType getChecksumType() const;

    /**
     * \brief Set the byte order of the checksum: big endian by default.
     * \param encoding The Data Representation. CRC_A and CRC_B are little endian on the cards.
     */
    void setDataRepresentation(const std::shared_ptr<DataRepresentation> &encoding);

    /**
     * \brief Get the byte order of the checksum.
     * \return The Data Representation.
     */
    std::shared_ptr<DataRepresentation> getDataRepresentation() const;

    /**
     * \brief Check the field dependecy with another one.
     * \param field The field to check with.
     * \return True if this field is calculated from bits of the other field, false otherwise.
     */
    bool checkFieldDependecy(std::shared_ptr<DataField> field) override;

    /**
     * \brief Calculate the checksum.
     * \param data The data of the whole format.
     * \return The checksum, in the byte order of the field.
     */
    BitsetStream getLinearData(const BitsetStream &data) const override;

    /**
     * \brief Check the checksum. Throws if it doesn't match.
     * \param data The data of the whole format.
     */
    void setLinearData(const ByteVector &data) override;

    /**
     * \brief Check the current field skeleton with another field.
     * \param field The field to check.
     * \return True on success, false otherwise.
     */
    bool checkSkeleton(std::shared_ptr<DataField> field) const override;

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief UnSerialize a XML node to the current object.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override;

  protected:
    /**
     * \brief Get the bytes covered by the checksum.
     */
    ByteVector getCoveredData(const BitsetStream &data) const;

    ChecksumType d_checksumType;

    std::shared_ptr<DataRepresentation> d_dataRepresentation;
};
}

#endif /* LOGICALACCESS_CHECKSUMDATAFIELD_HPP */

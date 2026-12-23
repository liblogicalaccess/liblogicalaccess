/**
 * \file ndefmessage.hpp
 * \author Remi W
 * \brief NFC data.
 */

#ifndef LOGICALACCESS_NFCDATA_HPP
#define LOGICALACCESS_NFCDATA_HPP

#include <logicalaccess/xmlserializable.hpp>
#include <logicalaccess/bufferhelper.hpp>

namespace logicalaccess
{
  class LLA_CORE_API NfcData : public XmlSerializable
  {
  public:
    NfcData();
    NfcData(char type);
    ~NfcData();
    static ByteVector dataToTLV(std::shared_ptr<NfcData> data);
    static std::vector<std::shared_ptr<NfcData> > tlvToData(ByteVector tlv);
    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;
    char getType() const;
    void setType(char type);
  protected:
    /**
     * \brief Read the length field of a TLV.
     *
     * The length is one byte for 0 to 254. For 255 or more it is the byte 0xFF followed
     * by two bytes (big endian), see the NFC Forum Type 2 Tag specification.
     *
     * \param tlv The bytes that hold the TLVs.
     * \param index The position of the length field. On success it is the position of
     * the first byte of the value.
     * \param length The length that was read.
     * \return false when the length field does not fit into the buffer; \p index and
     * \p length are not changed then.
     */
    static bool readTlvLength(const ByteVector &tlv, size_t &index, size_t &length);

    char m_type;
  };
}

#endif

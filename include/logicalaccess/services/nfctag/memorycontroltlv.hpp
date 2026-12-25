/**
 * \file memorycontroltlv.hpp
 * \author Remi W
 * \brief Memory control tlv.
 */

#ifndef LOGICALACCESS_MEMORYCONTROLTLV_HPP
#define LOGICALACCESS_MEMORYCONTROLTLV_HPP

#include <logicalaccess/services/nfctag/nfcdata.hpp>
#include <cmath>

namespace logicalaccess
{
  #define TLV_RFU 0x00

  /**
   * \brief The memory control TLV of an NFC Forum Type 2 Tag (0x02): it gives the position of a
   * reserved area, that must not be used for data.
   */
  class LLA_CORE_API MemoryControlTlv : public NfcData
  {
  public:
    MemoryControlTlv();
    MemoryControlTlv(ByteVector data);
    MemoryControlTlv(int byteAddr, unsigned char size);
    ~MemoryControlTlv();
    /**
     * \brief The address in bytes of the reserved area.
     */
    int getByteAddr() const;
    void setByteAddr(int addr);
    unsigned char getPageAddr() const;
    void setPageAddr(unsigned char pageAddr);
    unsigned char getOffset() const;
    void setOffset(unsigned char offset);
    /**
     * \brief The size in bytes of the reserved area.
     */
    unsigned char getSize() const;
    void setSize(unsigned char size);
    /**
     * \brief The number of bytes per page, as a power of two.
     */
    unsigned char getBytesPerPage() const;
    void setBytesPerPage(unsigned char bytesPerPage);


    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief Decode a TLV.
     * \return The memory control, or null if it is not made of exactly 5 bytes.
     */
    static std::shared_ptr<MemoryControlTlv> tlvToMemoryControl(ByteVector tlv);

    /**
     * \brief Encode the TLV. The position of the reserved area is calculated again.
     */
    static ByteVector memoryControlToTLV(std::shared_ptr<MemoryControlTlv> data);

  private:
    void calculateReservedPosition();
    int _byteAddr;
    unsigned char _pageAddr;
    unsigned char _offset;
    unsigned char _size;
    unsigned char _bytesPerPage;
  };

}

#endif

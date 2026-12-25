/**
 * \file lockcontroltlv.hpp
 * \author Remi W
 * \brief Lock control tlv.
 */

#ifndef LOGICALACCESS_LOCKCONTROLTLV_HPP
#define LOGICALACCESS_LOCKCONTROLTLV_HPP

#include <logicalaccess/services/nfctag/nfcdata.hpp>
#include <cmath>

namespace logicalaccess
{
  /**
   * \brief The lock control TLV of an NFC Forum Type 2 Tag (0x01): it gives the position of the
   * dynamic lock bits.
   * The position of the lock bytes is calculated from the size of the memory by
   * lockControlToTLV().
   */
  class LLA_CORE_API LockControlTlv : public NfcData
  {
  public:
    LockControlTlv();
    LockControlTlv(ByteVector data);
    LockControlTlv(int ad, unsigned char nodlb = 0x10, unsigned char blplb  = 0x04);
    ~LockControlTlv();
    /**
     * \brief The size in bytes of the data area after the first 64 bytes of the memory.
     */
    int getAdditionalDataSize() const;
    void setAdditionalDataSize(int additionalDataSize);
    unsigned char  getNumberOfDynamicLockBits() const;
    void setNumberOfDynamicLockBits(unsigned char numberOfDynamicLockBits);
    unsigned char  getBytesLockedPerLockBit() const;
    void setBytesLockedPerLockBit(unsigned char bytesLockedPerLockBit);
    /**
     * \brief The number of bytes per page, as a power of two.
     */
    unsigned char  getBytesPerPage() const;
    void setBytesPerPage(unsigned char bytesPerPage);
    unsigned char  getOffset() const;
    void setOffest(unsigned char offset);
    unsigned char  getPageAddr() const;
    void setPageAddr(unsigned char pageAddr);
    unsigned char  getDynamicLockBytesPosition() const;
    void setDynamicLockBytesPosition(unsigned char dynamicLockBytesPosition);

    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief Decode a TLV.
     * \return The lock control, or null if it is not made of exactly 5 bytes.
     */
    static std::shared_ptr<LockControlTlv> tlvToLockControl(ByteVector tlv);

    /**
     * \brief Encode the TLV. The position of the lock bytes is calculated again.
     */
    static ByteVector lockControlToTLV(std::shared_ptr<LockControlTlv> data);
  private:
    void calculateLockPosition();
    int  _additionalDataSize;
    unsigned char  _numberOfDynamicLockBits;
    unsigned char  _bytesLockedPerLockBit;
    unsigned char  _bytesPerPage;
    unsigned char  _offset;
    unsigned char  _pageAddr;
    unsigned char  _dynamicLockBytesPosition;

  };
}

#endif

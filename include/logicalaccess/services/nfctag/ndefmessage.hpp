/**
 * \file ndefmessage.hpp
 * \author Adrien J. <adrien-dev@islog.com>
 * \brief NDEF Message.
 */

#ifndef LOGICALACCESS_NDEFMESSAGE_HPP
#define LOGICALACCESS_NDEFMESSAGE_HPP

#include <logicalaccess/services/nfctag/textrecord.hpp>
#include <logicalaccess/services/nfctag/nfcdata.hpp>
#include <logicalaccess/services/nfctag/urirecord.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
  #define NDEF_MESSAGE 0x03
/**
 * \brief The type of the well-known records.
 */
enum NdefType
{
    Text = 0x54,
    Uri  = 0x55
};

/**
 * \brief An NDEF message: the list of records written on an NFC tag.
 */
class LLA_CORE_API NdefMessage : public NfcData
{
  public:
    NdefMessage();
    /**
     * \brief Decode a message, without its TLV. Chunked records are not supported.
     * \throw std::invalid_argument if the data is truncated.
     */
    explicit NdefMessage(const ByteVector &data);
    virtual ~NdefMessage()
    {
    }

    /**
     * \brief Get the bytes of the message, without TLV. See NdefMessageToTLV().
     */
    ByteVector encode();

    void addRecord(std::shared_ptr<NdefRecord> record)
    {
        m_records.push_back(record);
    }
    /**
     * \brief Remove a record.
     * \param i The index of the record, from 0. It is not checked.
     */
    void removeRecord(unsigned int i);
    /**
     * \brief Add a text record.
     * \param text The text, already encoded as told by utf.
     * \param language The language code, such as "en".
     * \param utf The encoding of the text.
     */
    void addTextRecord(std::string text, std::string language, UTF utf = UTF_8);
    void addEmptyRecord();
    /**
     * \brief Add an URI record.
     * \param uri The URI, without the prefix given by uritype.
     * \param uritype The prefix, stored as a single byte on the tag.
     */
    void addUriRecord(std::string uri, UriType uritype);
    /**
     * \brief Add a record with any content.
     * \param mimeType The type of the content, such as "text/vcard".
     * \param payload The content.
     */
    void addMimeMediaRecord(std::string mimeType, ByteVector payload);

    size_t getRecordCount() const
    {
        return m_records.size();
    }
    std::vector<std::shared_ptr<NdefRecord>> &getRecords()
    {
        return m_records;
    }

    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief Get the first NDEF message of a list of TLV.
     * \return The message, or null if there is none or if it is truncated.
     */
    static std::shared_ptr<NdefMessage> TLVToNdefMessage(ByteVector tlv);

    /**
     * \brief Encode the message as a TLV, followed by the terminator TLV (0xFE).
     * \throw std::invalid_argument if the message has more than 0xFFFE bytes.
     */
    static ByteVector NdefMessageToTLV(std::shared_ptr<NdefMessage> record);

  private:
    std::vector<std::shared_ptr<NdefRecord>> m_records;
};
}

#endif

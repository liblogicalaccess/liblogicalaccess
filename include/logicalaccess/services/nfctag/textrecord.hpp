/**
 * \file textrecord.hpp
 * \author Remi W
 * \brief Text Record.
 */

#ifndef LOGICALACCESS_TEXTRECORD_HPP
#define LOGICALACCESS_TEXTRECORD_HPP

#include <logicalaccess/services/nfctag/ndefrecord.hpp>

namespace logicalaccess
{
  /**
   * \brief The encoding of a text record.
   */
  enum UTF
  {
      UTF_8        = 0x00,
      UTF_16       = 0x01
  };

/**
 * \brief An NDEF record with a text and its language.
 */
class LLA_CORE_API TextRecord : public NdefRecord
{
  public:
    TextRecord()
        : NdefRecord(), m_utf(UTF_8)
    {
    }
    virtual ~TextRecord()
    {
    }

    void init(TNF tnf, ByteVector type, ByteVector id, ByteVector payload) override;
    void setLanguage(std::string language, UTF utf = UTF_8);
    std::string getLanguage() const;
    /**
     * \brief Set the text. The payload is updated.
     */
    void setCleanPayload(std::string cleanPayload);
    /**
     * \brief The text, without the header and the language that precede it in the payload.
     */
    std::string getCleanPayload() const;
    void setUTF(UTF utf);
    UTF getUTF() const;
    /**
     * \brief Build the payload from the text, the language and the encoding. The setters call it.
     */
    void updatePayload();
  private:
    std::string m_language;
    std::string m_cleanPayload;
    UTF m_utf;
};
}

#endif

/**
 * \file elatecsimpleprotocolreadercardadapter.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Reader/card adapter for the Simple Protocol of the Elatec TWN4.
 */

#ifndef LOGICALACCESS_ELATECSIMPLEPROTOCOLREADERCARDADAPTER_HPP
#define LOGICALACCESS_ELATECSIMPLEPROTOCOLREADERCARDADAPTER_HPP

#include <cstdint>

#include <logicalaccess/cards/readercardadapter.hpp>
#include <logicalaccess/plugins/readers/elatec/lla_readers_elatec_api.hpp>

namespace logicalaccess
{
/**
 * \brief The commands of the Simple Protocol used by the library: API, then function.
 */
enum ElatecSimpleCommand : uint16_t
{
    ESC_GET_VERSION_STRING       = 0x0004,
    ESC_SEARCH_TAG               = 0x0500,
    ESC_SET_RF_OFF               = 0x0501,
    ESC_SET_TAG_TYPES            = 0x0502,
    ESC_SM4X00_GENERIC           = 0x0901,
    ESC_MIFARE_CLASSIC_LOGIN     = 0x0B00,
    ESC_MIFARE_CLASSIC_READ      = 0x0B01,
    ESC_MIFARE_CLASSIC_WRITE     = 0x0B02,
    ESC_MIFARE_CLASSIC_INCREMENT = 0x0B05,
    ESC_MIFARE_CLASSIC_DECREMENT = 0x0B06,
    ESC_MIFARE_CLASSIC_COPY      = 0x0B07,
    ESC_ISO14443A_GET_ATS        = 0x1200,
    ESC_ISO14443_4_CHECK         = 0x1202,
    ESC_ISO14443_4_TDX           = 0x1203,
    ESC_ISO14443A_GET_SAK        = 0x1205
};

/**
 * \brief The Simple Protocol of the TWN4: a command, then its answer, in ASCII or in binary
 * and with an optional CRC.
 */
class LLA_READERS_ELATEC_API ElatecSimpleProtocolReaderCardAdapter
    : public ReaderCardAdapter
{
  public:
    /**
     * \brief Constructor.
     * \param binary Use the binary format, not the ASCII one.
     * \param useCRC Add a CRC to the messages.
     */
    explicit ElatecSimpleProtocolReaderCardAdapter(bool binary = false,
                                                   bool useCRC = false);

    /**
     * \brief Create the message for a command.
     * \param command The API number, the function number and the parameters.
     */
    ByteVector adaptCommand(const ByteVector &command) override;

    /**
     * \brief Check an answer and get its content.
     * \param answer The message, without its length or its carriage return.
     * \return The answer, without the error code.
     */
    ByteVector adaptAnswer(const ByteVector &answer) override;

    /**
     * \brief Send a command to the reader.
     * \param command The command.
     * \param parameters The parameters.
     * \param timeout The timeout in milliseconds, -1 for the default one.
     * \return The answer, without the error code.
     */
    ByteVector execute(ElatecSimpleCommand command,
                       const ByteVector &parameters = ByteVector(), long timeout = -1);

    /**
     * \brief Send a command whose answer starts with a result.
     * \param command The command.
     * \param parameters The parameters.
     * \param data The answer that follows the result.
     * \param timeout The timeout in milliseconds, -1 for the default one.
     * \return The result: false if the reader or the card refused the command.
     */
    bool tryExecute(ElatecSimpleCommand command, const ByteVector &parameters,
                    ByteVector &data, long timeout = -1);

    /**
     * \brief Get an array that starts with its length, on one byte.
     */
    static ByteVector readArray(const ByteVector &data, size_t offset = 0);

    static uint16_t calculateCRC(const ByteVector &data);

  private:
    bool d_binary;
    bool d_useCRC;
};
}

#endif

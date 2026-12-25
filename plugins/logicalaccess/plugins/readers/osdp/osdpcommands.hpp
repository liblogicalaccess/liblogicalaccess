/**
 * \file osdpcommands.hpp
 * \author Adrien J. <adrien-dev@islog.com>
 * \brief OSDP commands.
 */

#ifndef LOGICALACCESS_OSDPCOMMANDS_HPP
#define LOGICALACCESS_OSDPCOMMANDS_HPP

#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/readers/osdp/osdpchannel.hpp>

#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>
#include <array>
#include <chrono>
#include <string>
#include <vector>
#include <functional>

namespace logicalaccess
{
#define CMD_ODSP "ODSP"

/**
 * \brief What to do with the temporary state of a LED.
 */
enum class TemporaryControleCode : uint8_t
{
    NOP                      = 0x00,
    CancelTemporaryOperation = 0x01,
    SetTemporaryState        = 0x02
};

/**
 * \brief What to do with the permanent state of a LED.
 */
enum class PermanentControlCode : uint8_t
{
    NotPermanentState = 0x00,
    SetPermanentState = 0x01
};

enum class OSDPColor : uint8_t
{
    Black = 0x00,
    Red   = 0x01,
    Green = 0x02,
    Amber = 0x03,
    Blue  = 0x04
};

enum class ReaderTamperStatus : uint8_t
{
    Normal = 0x00,
    NotConnected = 0x01,
    Tamper = 0x02
};

/** Status of an input, see inputStatus. The first two are the only ones without supervision. */
enum class OSDPInputStatus : uint8_t
{
    Inactive = 0x00,
    Active = 0x01,
    ShortCircuit = 0x02,
    OpenCircuit = 0x03,
    Fault = 0x04,
    Unknown = 0x05
};

enum class DataFormatCode : uint8_t
{
    RawFormat = 0x00,
    WiegandFormat = 0x01
};

enum class ReadDirection : uint8_t
{
    ForwardRead = 0x00,
    ReverseRead = 0x01
};

/**
 * \brief The status of a file transfer. The negative ones are errors.
 */
enum class FileTransferStatus : int16_t
{
    ReadyToProceed = 0,
    Processed = 1,
    Rebooting = 2,
    Finishing = 3,
    Abort = -1,
    UnrecognizedContent = -2,
    InvalidData = -3
};

/**
 * \brief The body part to read.
 */
enum class BiometricType : uint8_t
{
    Default = 0x00,
    RightThumbPrint = 0x01,
    RightIndexFingerPrint = 0x02,
    RightMiddleFingerPrint = 0x03,
    RightRingFingerPrint = 0x04,
    RightLittleFingerPrint = 0x05,
    LeftThumbPrint = 0x06,
    LeftIndexFingerPrint = 0x07,
    LeftMiddleFingerPrint = 0x08,
    LeftRingFingerPrint = 0x09,
    LeftLittleFingerPrint = 0x0a,
    RightIrisScan = 0x0b,
    RightRetinaScan = 0x0c,
    LeftIrisScan = 0x0d,
    LeftRetinaScan = 0x0e,
    FullFaceImage = 0x0f,
    RightHandGeometry = 0x10,
    LeftHandGeometry = 0x11
};

/**
 * \brief The format of a biometric template.
 */
enum class BiometricFormat : uint8_t
{
    Default = 0x00,
    RawPGM = 0x01,
    ANSI_Template71 = 0x02
};

enum class BiometricStatus : uint8_t
{
    Success = 0x00,
    Timeout = 0x01,
    UnknownError = 0xff    
};

/**
 * \brief A command for a LED. It has a temporary state, that ends after a time, and a permanent one.
 * In each state, the LED alternates between two colors.
 */
typedef struct t_led_cmd
{
    uint8_t reader;
    uint8_t ledNumber;
    TemporaryControleCode tempControlCode;
    /**
     * \brief Time with tempOnColor, x 100 ms.
     */
    uint8_t tempOnTime;
    /**
     * \brief Time with tempOffColor, x 100 ms.
     */
    uint8_t tempOffTime;
    OSDPColor tempOnColor;
    OSDPColor tempOffColor;
    /**
     * \brief Duration of the temporary state, x 100 ms: the low byte. timerMSB is the high byte.
     */
    uint8_t timerLSB;
    uint8_t timerMSB;
    PermanentControlCode permControlCode;
    /**
     * \brief Time with permOnColor, x 100 ms.
     */
    uint8_t permOnTime;
    /**
     * \brief Time with permOffColor, x 100 ms.
     */
    uint8_t permOffTime;
    OSDPColor permOnColor;
    OSDPColor permOffColor;
} s_led_cmd;

/**
 * \brief A command for the buzzer.
 */
typedef struct t_buz_cmd
{
    uint8_t reader;
    /**
     * \brief 1 to stop, 2 for the default tone.
     */
    uint8_t toneCode;
    /**
     * \brief Time with the sound, x 100 ms.
     */
    uint8_t onTime;
    /**
     * \brief Time without the sound, x 100 ms.
     */
    uint8_t offTime;
    /**
     * \brief The number of times to repeat this. 0 to never stop.
     */
    uint8_t count;
} s_buz_cmd;

#define OSDP_CMD_TEXT_MAX_LEN 32

/**
 * \brief A text for the screen of the reader.
 */
typedef struct t_text_cmd
{
    uint8_t reader;
    /**
     * \brief 1: permanent, 2: permanent with line wrap, 3: temporary, 4: temporary with line wrap.
     */
    uint8_t controlCode;
    /**
     * \brief Duration of a temporary text, in seconds.
     */
    uint8_t tempTime;
    /**
     * \brief The row of the first character, from 1.
     */
    uint8_t offsetRow;
    /**
     * \brief The column of the first character, from 1.
     */
    uint8_t offsetCol;
    /**
     * \brief The number of characters in data.
     */
    uint8_t length;
    uint8_t data[OSDP_CMD_TEXT_MAX_LEN];
} s_text_cmd;

/**
 * \brief The identification of a reader.
 */
typedef struct t_pdid_report
{
    uint8_t vendorCode1;
    uint8_t vendorCode2;
    uint8_t vendorCode3;
    uint8_t modelNumber;
    uint8_t version;
    uint32_t serialNumber;
    uint8_t firmwareMajor;
    uint8_t firmwareMinor;
    uint8_t firmwareBuild;
} s_pdid_report;

/**
 * \brief A capability of a reader. The function codes, and the meaning of the two other fields, are
 * in the OSDP specification.
 */
typedef struct t_pdcap_report
{
    uint8_t functionCode;
    uint8_t compliance;
    uint8_t numberOf;
} s_pdcap_report;

/**
 * \brief The status of a reader. Each field is 0 if everything is normal.
 */
typedef struct t_lstat_report
{
    uint8_t tamperStatus;
    uint8_t powerStatus;
} s_lstat_report;

#define OSDP_EVENT_MAX_LEN 64

/**
 * \brief The bits of a card, see OsdpReaderEvent.
 */
typedef struct t_carddata_raw
{
    uint8_t readerNumber;
    DataFormatCode formatCode;
    uint16_t bitCount;
    uint8_t data[OSDP_EVENT_MAX_LEN];
} s_carddata_raw;

/**
 * \brief The characters of a card, see OsdpReaderEvent.
 */
typedef struct t_carddata_fmt
{
    uint8_t readerNumber;
    ReadDirection readDirection;
    uint8_t characterCount;
    uint8_t data[OSDP_EVENT_MAX_LEN];
} s_carddata_fmt;

/**
 * \brief The keys that were pressed, see OsdpReaderEvent.
 */
typedef struct t_keypad
{
    uint8_t readerNumber;
    uint8_t digitCount;
    uint8_t data[OSDP_EVENT_MAX_LEN];
} s_keypad;

/**
 * \brief The communication settings of a reader.
 */
typedef struct t_com
{
    uint8_t address;
    uint32_t baudrate;
} s_com;

/**
 * \brief The answer of the reader during a file transfer.
 */
typedef struct t_ftstat
{
    /**
     * \brief Flags. 0x04: the reader wants to be polled to give its final status.
     */
    uint8_t action;
    /**
     * \brief How long to wait before the next message, in milliseconds.
     */
    uint16_t delay;
    FileTransferStatus statusDetail;
    /**
     * \brief The maximum size of the next messages, or 0 to not change it.
     */
    uint16_t updateMsgMax;
} s_ftstat;

#define OSDP_BIOTEMPLATE_MAX_LEN 512

/**
 * \brief The answer of a bioRead().
 */
typedef struct t_bioreadr
{
    uint8_t readerNumber;
    BiometricStatus status;
    BiometricType bioType;
    uint8_t bioQuality;
    uint16_t bioLength;
    uint8_t bioTemplate[OSDP_BIOTEMPLATE_MAX_LEN];
} s_bioreadr;

/**
 * \brief The answer of a bioMatch().
 */
typedef struct t_biomatchr
{
    uint8_t readerNumber;
    BiometricStatus status;
    /**
     * \brief How much it matches: 0 for not at all, 0xff for the best match.
     */
    uint8_t score;
} s_biomatchr;

/**
 * \brief The part of a PIV object to read, see OSDPCommands::getPIVData().
 */
typedef struct t_pivdata
{
    uint8_t objectId1;
    uint8_t objectId2;
    uint8_t objectId3;
    uint8_t elementId;
    uint16_t dataOffset;
    bool shortOffset; /**< Send the offset on 1 byte, as some readers expect, instead of 2 */
} s_pivdata;

/** What a smartcard authentication refers to, see NIST SP 800-78. */
typedef struct t_card_key
{
    uint8_t algorithm;
    uint8_t key;
} s_card_key;

/** Secure PIN entry. The fields are those of PIN_VERIFY_STRUCTURE from PC/SC part 10. */
typedef struct t_pin_entry
{
    uint8_t reader;
    uint8_t firstDigitTimeout; /**< Seconds, 0 for the default of the reader */
    uint8_t digitTimeout;      /**< Seconds, once a key was pressed */
    uint8_t formatString;      /**< bmFormatString: PIN format, justification and position */
    uint8_t pinBlockString;    /**< bmPINBlockString: size of the PIN length and of the block */
    uint8_t pinLengthFormat;   /**< bmPINLengthFormat: position of the PIN length */
    uint8_t minDigits;
    uint8_t maxDigits;
    uint8_t validationCondition; /**< 1: maximum size, 2: validation key, 4: timeout */
    uint8_t messageCount;
    uint16_t language;
    uint8_t messageIndex;
    std::array<uint8_t, 3> teoPrologue;
    ByteVector apdu; /**< Where the reader inserts the PIN before it is sent to the card */
} s_pin_entry;

typedef struct t_pin_result
{
    uint8_t reader;
    uint8_t status; /**< Defined by the reader */
    uint8_t tries;
} s_pin_result;

enum class OutputControlCode : uint8_t
{
    NOP                   = 0x00,
    PermanentOffAbort     = 0x01, /**< Permanently off, stop any timed operation */
    PermanentOnAbort      = 0x02, /**< Permanently on, stop any timed operation */
    PermanentOffAllow     = 0x03, /**< Permanently off, once the timed operation is over */
    PermanentOnAllow      = 0x04, /**< Permanently on, once the timed operation is over */
    TemporaryOn           = 0x05, /**< On until the timer expires, then back to permanent state */
    TemporaryOff          = 0x06  /**< Off until the timer expires, then back to permanent state */
};

/**
 * \brief A command for an output of the reader.
 */
typedef struct t_output_cmd
{
    uint8_t outputNumber;
    OutputControlCode controlCode;
    uint16_t timer; /**< x 100 ms */
} s_output_cmd;

/**
 * \brief A manufacturer specific command, or its answer.
 */
typedef struct t_manufacturer
{
    std::array<uint8_t, 3> vendorCode; /**< As transmitted */
    ByteVector data;
} s_manufacturer;

/**
 * \brief A card or a key press: the reader number, the data, and its number of bits.
 * The data is empty if the reader only tells that a card is present.
 */
typedef std::function<void(uint8_t, ByteVector, uint16_t)> OsdpReaderEvent;
/**
 * \brief A card was removed. The parameter is the reader number.
 */
typedef std::function<void(uint8_t)> OsdpCardRemovedEvent;
/** One status byte per input, output or reader. */
typedef std::function<void(const ByteVector&)> OsdpStatusEvent;
typedef std::function<void(const s_manufacturer&)> OsdpManufacturerEvent;
typedef std::function<void(s_bioreadr&)> OsdpBioReadEvent;
typedef std::function<void(s_biomatchr&)> OsdpBioMatchEvent;
/**
 * \brief The status of the reader changed: whether it is tampered with, and whether it has a power
 * failure.
 */
typedef std::function<void(bool, bool)> OsdpTamperEvent;

/**
 * \brief OSDP Commands class.
 */
class LLA_READERS_OSDP_API OSDPCommands : public Commands
{
  public:
    OSDPCommands()
        : Commands(CMD_ODSP)
    {
        initCommands();
    }

    explicit OSDPCommands(std::string ct)
        : Commands(ct)
    {
        initCommands();
    }

    ~OSDPCommands()
    {
    }

    /**
     * \brief Start again with a new channel, without secure channel.
     * \param address The address of the reader.
     * \param installMode Allow the default key (SCBK-D), which is public. Only use it to set the first
     * key of a reader.
     */
    void initCommands(unsigned char address = 0, bool installMode = false);

    /**
     * \brief Ask the reader what happened since the last poll. This has to be done regularly.
     * The handler of the event is called, see the set functions below.
     * \return The answer of the reader.
     */
    std::shared_ptr<OSDPChannel> poll() const;

    /**
     * \brief The first step of the secure channel: exchange random numbers with the reader.
     * \throw LibLogicalAccessException if the reader refuses, or if it wants the default key outside of
     * the install mode.
     */
    std::shared_ptr<OSDPChannel> challenge() const;

    /**
     * \brief The second step of the secure channel: prove to the reader that we know the key.
     * \throw LibLogicalAccessException if the reader refuses.
     */
    std::shared_ptr<OSDPChannel> sCrypt() const;
    
    /**
     * \brief Change the key of the secure channel (SCBK) in the reader.
     * \param key The new key, 16 bytes.
     * \throw LibLogicalAccessException if the reader refuses.
     */
    std::shared_ptr<OSDPChannel> keySet(const ByteVector& key) const;

    /**
     * \brief Control a LED.
     * \return The answer, OSDP_NAK if the reader refuses. This is also the case of the other
     * functions that return a channel, unless they tell that they throw.
     */
    std::shared_ptr<OSDPChannel> led(s_led_cmd &led) const;

    /**
     * \brief Control the buzzer.
     */
    std::shared_ptr<OSDPChannel> buz(s_buz_cmd &led) const;
    
    /**
     * \brief Show a text on the screen.
     * \throw std::invalid_argument if the text has more than 32 characters.
     */
    std::shared_ptr<OSDPChannel> text(s_text_cmd &text) const;
    
    /**
     * \brief Change the address and the baud rate of the reader.
     * \return The settings the reader will use, which can be different.
     * \warning The settings of this object, and of the serial port, are not changed.
     */
    s_com setCommunicationSettings(uint8_t address, uint32_t baudrate) const;
    
    /**
     * \brief Send a whole file, such as a firmware, and wait until the reader has processed it.
     * \param file The content of the file.
     * \param transferType The type of file. 1 is for any content the reader recognizes.
     * \return The last status: check that it is not an error.
     * \throw LibLogicalAccessException if the reader refuses, or doesn't finish. The transfer is then
     * aborted.
     */
    s_ftstat fileTransfer(ByteVector file, uint8_t transferType = 0x01) const;
    
    /**
     * \brief Send a part of a file.
     * \param totalSize The size of the whole file.
     * \param offset The position of this part in the file.
     * \param fragment The content of this part, see getFileFragmentSize().
     * \param transferType The type of file.
     */
    s_ftstat fileTransfer(uint32_t totalSize, uint32_t offset, ByteVector fragment, uint8_t transferType = 0x01) const;

    /**
     * \brief Choose how smartcards are used.
     * \param profile 0 to only receive their identifier, 1 for the transparent mode, that allows
     * sendTransparentCommand().
     */
    std::shared_ptr<OSDPChannel> setProfile(unsigned char profile) const;

    /**
     * \brief Ask the reader for its current profile, see setProfile().
     */
    std::shared_ptr<OSDPChannel> getProfile() const;
    
    /**
     * \brief Get the identification of the reader.
     */
    s_pdid_report pdID() const;
    
    /**
     * \brief Get the capabilities of the reader.
     */
    std::vector<s_pdcap_report> pdCAP() const;
    
    /**
     * \brief Get the tamper and power status of the reader.
     */
    s_lstat_report localStatus() const;
    
    /**
     * \brief Decode a status that was already received, for example by poll().
     */
    s_lstat_report localStatus(std::shared_ptr<OSDPChannel> channel) const;
    
    /**
     * \brief Get the status of the inputs, one byte each, see OSDPInputStatus.
     */
    ByteVector inputStatus() const;
    
    /**
     * \brief Decode a status that was already received, for example by poll().
     */
    ByteVector inputStatus(std::shared_ptr<OSDPChannel> channel) const;
    
    /**
     * \brief Get the status of the outputs, one byte each: 0 if it is off, 1 if it is on.
     */
    ByteVector outputStatus() const;
    
    /**
     * \brief Decode a status that was already received, for example by poll().
     */
    ByteVector outputStatus(std::shared_ptr<OSDPChannel> channel) const;
    
    /**
     * \brief Get the status of the first reader attached to this device.
     */
    ReaderTamperStatus readerTamperStatus() const;
    
    /**
     * \brief Decode a status that was already received, for example by poll().
     */
    ReaderTamperStatus readerTamperStatus(std::shared_ptr<OSDPChannel> channel) const;
    
    /**
     * \brief Stop the current operation of the reader, such as a file transfer.
     * \throw LibLogicalAccessException if the reader refuses.
     */
    std::shared_ptr<OSDPChannel> abort() const;
    
    /**
     * \brief Ask the user for a biometric. The result is given later by poll(), see
     * setBioReadEventHandler().
     * \param type The body part.
     * \param format The format of the template.
     * \param quality The minimum quality.
     * \param reader The reader number.
     */
    std::shared_ptr<OSDPChannel> bioRead(BiometricType type, BiometricFormat format, uint8_t quality, uint8_t reader = 0) const;
    
    /**
     * \brief Ask the user for a biometric, and compare it to a template. The result is given later by
     * poll(), see setBioMatchEventHandler().
     * \param bioTemplate The template to compare to.
     * \param type,format,quality,reader See bioRead().
     */
    std::shared_ptr<OSDPChannel> bioMatch(BiometricType type, BiometricFormat format, uint8_t quality, ByteVector& bioTemplate, uint8_t reader = 0) const;
    
    /**
     * \brief Request a PIV object, without waiting for it. See also readPIVData.
     */
    std::shared_ptr<OSDPChannel> getPIVData(s_pivdata& data) const;

    /**
     * \brief Read a PIV object, whatever the number of messages it takes.
     * \param timeout The longest time without receiving anything of the object.
     */
    ByteVector readPIVData(const s_pivdata &data,
                           std::chrono::milliseconds timeout = std::chrono::seconds(10)) const;

    /**
     * \brief Read a PIV object, or one of its elements.
     * \param objectId The object, such as PIV_OBJECT_CHUID.
     * \param elementId The tag of the element, such as PIV_TAG_FASCN. Readers can return this
     * element only.
     * \param timeout The longest time without receiving anything of the object.
     */
    PIVDataObject readPIVObject(uint32_t objectId, uint8_t elementId,
                                std::chrono::milliseconds timeout = std::chrono::seconds(10)) const;

    /**
     * \brief Run a general authenticate (OSDP_GENAUTH) with the card.
     * \param data The dynamic authentication template.
     * \param timeout The longest time without receiving anything of the answer.
     * \param countReferences Whether the total length sent to the reader includes the
     * algorithm and key references. Implementations differ: try false if the reader refuses.
     * \return The answer of the card.
     */
    ByteVector generalAuthenticate(const s_card_key &key, const ByteVector &data,
                                   std::chrono::milliseconds timeout = std::chrono::seconds(10),
                                   bool countReferences = true) const;

    /**
     * \brief Send a challenge (OSDP_CRAUTH) to the card. See generalAuthenticate.
     */
    ByteVector challengeAuthenticate(const s_card_key &key, const ByteVector &challenge,
                                     std::chrono::milliseconds timeout = std::chrono::seconds(10),
                                     bool countReferences = true) const;

    /**
     * \brief Let the user enter a PIN on the reader, which gives it to the card.
     * Requires the transparent mode, and a reader with the capability 15.
     */
    s_pin_result enterPIN(const s_pin_entry &entry,
                          std::chrono::milliseconds timeout = std::chrono::seconds(60)) const;
    
    /**
     * \brief Send an APDU to the smartcard. This requires the transparent mode, see setProfile().
     */
    std::shared_ptr<OSDPChannel> sendTransparentCommand(const ByteVector &command) const;

    /**
     * \brief End the communication with the smartcard, in transparent mode.
     */
    std::shared_ptr<OSDPChannel> disconnectFromSmartcard() const;

    /**
     * \brief Control one or several outputs.
     * \return The answer: OSDP_OSTATR with the output status, or OSDP_ACK.
     */
    std::shared_ptr<OSDPChannel> output(const std::vector<s_output_cmd> &outputs) const;

    /**
     * \brief Send a manufacturer specific command.
     * \return The answer, see manufacturerReply if it is OSDP_MFGREP.
     */
    std::shared_ptr<OSDPChannel> manufacturerCommand(const s_manufacturer &command) const;

    /**
     * \brief Decode the answer of a manufacturerCommand().
     * \throw LibLogicalAccessException if this is not an OSDP_MFGREP.
     */
    s_manufacturer manufacturerReply(std::shared_ptr<OSDPChannel> channel) const;

    /**
     * \brief Tell the reader the size of the largest reply we accept.
     */
    std::shared_ptr<OSDPChannel> setMaxReplySize(uint16_t size) const;

    /**
     * \brief Ask the reader to keep the card active.
     * \param duration The duration in milliseconds.
     */
    std::shared_ptr<OSDPChannel> keepActive(uint16_t duration) const;

    /**
     * \brief Get the size of the reader receive buffer from its capabilities, 0 if unknown.
     */
    uint16_t getReceiveBufferSize() const;

    /**
     * \brief Get the file fragment size to use for a maximum message size (0 if unknown).
     */
    static uint32_t getFileFragmentSize(uint32_t maxMessageSize);

    void setSecureChannel(std::shared_ptr<OSDPChannel> channel)
    {
        m_channel = channel;
    }

    std::shared_ptr<OSDPChannel> getChannel() const
    {
        return m_channel;
    }
    
    void setCardEventHandler(OsdpReaderEvent cardHandler)
    {
        handleCardEvent = cardHandler;
    }
    
    void setKeypadEventHandler(OsdpReaderEvent keypadHandler)
    {
        handleKeypadEvent = keypadHandler;
    }
    
    void setBioReadEventHandler(OsdpBioReadEvent bioreadHandler)
    {
        handleBioReadEvent = bioreadHandler;
    }
    
    void setTamperEventHandler(OsdpTamperEvent tamperHandler)
    {
        handleTamperEvent = tamperHandler;
    }

    void setBioMatchEventHandler(OsdpBioMatchEvent biomatchHandler)
    {
        handleBioMatchEvent = biomatchHandler;
    }

    void setCardRemovedEventHandler(OsdpCardRemovedEvent handler)
    {
        handleCardRemovedEvent = handler;
    }

    void setInputEventHandler(OsdpStatusEvent handler)
    {
        handleInputEvent = handler;
    }

    void setOutputEventHandler(OsdpStatusEvent handler)
    {
        handleOutputEvent = handler;
    }

    void setReaderTamperEventHandler(OsdpStatusEvent handler)
    {
        handleReaderTamperEvent = handler;
    }

    void setManufacturerEventHandler(OsdpManufacturerEvent handler)
    {
        handleManufacturerEvent = handler;
    }

  private:
  
    std::shared_ptr<OSDPChannel> stransmit() const;
    
    std::shared_ptr<OSDPChannel> transmit() const;

    ByteVector authenticateCard(OSDPCommandsType command, OSDPCommandsType reply,
                                const s_card_key &key, const ByteVector &data,
                                std::chrono::milliseconds timeout, bool countReferences) const;

    ByteVector receiveMultiPart(std::shared_ptr<OSDPChannel> answer, OSDPCommandsType reply,
                                std::chrono::milliseconds timeout) const;

    void abortQuietly() const;

    std::shared_ptr<OSDPChannel> checkNotNak(std::shared_ptr<OSDPChannel> channel,
                                             const std::string &command) const;
  
    std::shared_ptr<OSDPChannel> m_channel;
    
    OsdpReaderEvent handleCardEvent;
    
    OsdpReaderEvent handleKeypadEvent;
    
    OsdpBioReadEvent handleBioReadEvent;
    
    OsdpBioMatchEvent handleBioMatchEvent;
    
    OsdpTamperEvent handleTamperEvent;

    OsdpCardRemovedEvent handleCardRemovedEvent;

    OsdpStatusEvent handleInputEvent;

    OsdpStatusEvent handleOutputEvent;

    OsdpStatusEvent handleReaderTamperEvent;

    OsdpManufacturerEvent handleManufacturerEvent;
};
}

#endif /* LOGICALACCESS_OSDPCOMMANDS_HPP */

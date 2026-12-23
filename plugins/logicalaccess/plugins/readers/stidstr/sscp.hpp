/**
 * \file sscp.hpp
 * \brief Types of the SSCP v2 protocol.
 */

#ifndef LOGICALACCESS_SSCP_HPP
#define LOGICALACCESS_SSCP_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/readers/stidstr/lla_readers_stidstr_api.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * \brief What a reader can support, by bit number.
 */
enum class SSCPCapability : uint8_t
{
    LowFrequency      = 0,
    HighFrequency     = 1,
    UltraHighFrequency = 2,
    Bluetooth         = 3,
    Transparent       = 4,
    ProximityCheck    = 5,
    Led               = 6,
    Buzzer            = 7,
    Inputs            = 8,
    Outputs           = 9,
    Tamper            = 10,
    Keypad            = 11,
    Screen            = 12,
    Touchscreen       = 13,
    MatrixCode        = 16,
    SecureElement     = 17,
    SupervisedInputs  = 18,
    ExtendedOutputs   = 19, /**< relayActionEx and getRelayState */
    HostParameters    = 32,
    ManufacturerCommand = 33,
    BinaryUpload      = 34
};

struct LLA_READERS_STIDSTR_API SSCPDeviceCapabilities
{
    std::array<uint8_t, 3> manufacturer; /**< IEEE identifier */
    uint8_t model;
    std::array<uint8_t, 3> firmware; /**< Major, minor, release */
    uint8_t versionMajor;            /**< Of the protocol, such as 2.2.1 */
    uint8_t versionMinor;
    uint16_t versionPatch;
    uint64_t flags;

    bool has(SSCPCapability capability) const
    {
        return ((flags >> static_cast<unsigned int>(capability)) & 1) != 0;
    }
};

/**
 * \brief The standard metadata tags.
 */
enum class SSCPMetadata : uint16_t
{
    SerialNumber     = 0x0000,
    ManufacturerName = 0x0001,
    ProductName      = 0x0002,
    HardwareVersion  = 0x0003,
    FirmwareVersion  = 0x0004,
    LocalName        = 0x0010,
    RawSerialNumber  = 0x2000,
    MaxBaudrate      = 0x4000,
    MaxCommandLength = 0x4002,
    MaxAnswerLength  = 0x4003,
    InputCount       = 0x4010,
    OutputCount      = 0x4011,
    TamperCount      = 0x4012
};

/**
 * \brief The parameters the host can tell to the reader.
 */
enum class SSCPHostParameter : uint8_t
{
    SupervisionTimeout = 0x02, /**< Milliseconds */
    MaxAnswerLength    = 0x03
};

enum class SSCPColor : uint8_t
{
    Off     = 0,
    Green   = 1,
    Red     = 2,
    Orange  = 3,
    Blue    = 4,
    Yellow  = 5,
    Cyan    = 6,
    Magenta = 7,
    White   = 8
};

/**
 * \brief The standard user feedback sequences.
 */
enum class SSCPSequence : uint8_t
{
    Unchanged            = 0x00,
    Ready                = 0x01,
    FreeAccess           = 0x02,
    Lockdown             = 0x03,
    Emergency            = 0x04,
    Maintenance          = 0x05,
    DoorPreAlarm         = 0x06,
    DoorOpenTooLong      = 0x07,
    DoorForced           = 0x08,
    ReadingCredential    = 0x09,
    ProcessingCredential = 0x0A,
    WaitingCredential    = 0x0B,
    WaitingSecondFactor  = 0x0C,
    UnsupportedCredential = 0x10,
    AccessGranted        = 0x11,
    AccessDenied         = 0x12,
    InvalidConfiguration = 0x7C,
    TamperAlert          = 0x7D,
    HostError            = 0x7E,
    FeedbackOff          = 0x7F
};

/**
 * \brief Modifiers of the sequences, to be combined.
 */
enum SSCPSequenceModifier : uint8_t
{
    SSCP_SEQUENCE_SILENT        = 0x01,
    SSCP_SEQUENCE_NIGHT         = 0x02,
    SSCP_SEQUENCE_POWER_SAVING  = 0x04,
    SSCP_SEQUENCE_ACCESSIBILITY = 0x08
};

struct SSCPTamper
{
    bool enabled;
    uint8_t protection; /**< From 0 (none) to 3 (maximum) */
    bool alert;         /**< Not used to configure */
};

enum class SSCPInputState : uint8_t
{
    Closed        = 0,
    Open          = 1,
    ShortCircuit  = 2,
    BrokenCircuit = 3,
    ClosedFault   = 4,
    OpenFault     = 5
};

/**
 * \brief The states a supervised input went through since the last request, to be combined.
 */
enum SSCPInputNotification : uint8_t
{
    SSCP_INPUT_CLOSED         = 0x01,
    SSCP_INPUT_OPENED         = 0x02,
    SSCP_INPUT_SHORT_CIRCUIT  = 0x04,
    SSCP_INPUT_BROKEN_CIRCUIT = 0x08,
    SSCP_INPUT_FAULT          = 0x10
};

struct SSCPInput
{
    SSCPInputState state;
    uint8_t notifications;
};

enum class SSCPInputSupervision : uint8_t
{
    Unchanged    = 0,
    Unsupervised = 1,
    DoubleEOL    = 2, /**< Two end of line resistors */
    TripleEOL    = 3  /**< Three end of line resistors */
};

struct SSCPRelayConfiguration
{
    bool normallyClosed;
    bool save; /**< Keep the configuration after a reset */
};

struct SSCPRelayTimer
{
    uint8_t relay;
    uint16_t duration; /**< x 100 ms, SSCP_RELAY_PERMANENT, or 0 for the default state */
};

const uint8_t SSCP_RELAY_DEFAULT     = 0x00;   /**< relayAction: back to the default state */
const uint8_t SSCP_RELAY_UNCHANGED   = 0xFE;   /**< relayAction: keep the current state */
const uint8_t SSCP_RELAY_ACTIVE      = 0xFF;   /**< relayAction: active until told otherwise */
const uint16_t SSCP_RELAY_PERMANENT  = 0xFFFF; /**< relayActionEx: idem */

/**
 * \brief Additional sources for ScanGlobal, to be combined.
 */
enum SSCPScanFilter : uint8_t
{
    SSCP_SCAN_TOUCH  = 0x04,
    SSCP_SCAN_INPUTS = 0x08,
    SSCP_SCAN_UHF    = 0x20, /**< Reported as chips, not as events */
    SSCP_SCAN_TAMPER = 0x80
};

enum class SSCPScanEventType : uint8_t
{
    Keyboard = 0x09,
    Inputs   = 0x0F, /**< Something changed: see getInputStates or getInputStatesEx */
    Tamper   = 0x10,
    Touch    = 0x12
};

struct SSCPScanEvent
{
    SSCPScanEventType type;
    std::string keys;          /**< Keyboard: 0 to 9, * and # */
    std::vector<bool> tampers; /**< Tamper: whether each of them is in alert */
    bool touched;              /**< Touch */
    uint16_t x;
    uint16_t y;
};

typedef std::function<void(const SSCPScanEvent &)> SSCPScanEventHandler;

struct SSCPUHFTag
{
    ByteVector epc;
    uint8_t antenna;
    uint16_t readCount;
};

enum class SSCPObjectType : uint8_t
{
    Opaque        = 0x01,
    Firmware      = 0x02,
    Configuration = 0x03,
    LanguagePack  = 0x04,
    Text          = 0x05,
    VectorImage   = 0x06,
    RasterImage   = 0x07
};

enum class SSCPUploadResult
{
    Accepted,
    AcceptedAndReset, /**< The reader restarts: connect again */
    AlreadyUpToDate
};

enum class SSCPProximityStatus : uint8_t
{
    InTime       = 0x00,
    TooLate      = 0x01,
    Corrupted    = 0x02,
    NotAvailable = 0x0B, /**< Key not activated, or not authenticated with the card */
    CardError    = 0xE9
};

struct SSCPProximityAnswer
{
    SSCPProximityStatus status;
    ByteVector macData;
};

namespace sscp
{
/**
 * \brief Get the ATS from what follows the UID, whether it is preceded by its length or not.
 * \return The ATS starting with its TL byte, empty if absent or inconsistent.
 */
LLA_READERS_STIDSTR_API ByteVector parseATS(const ByteVector &data);

/**
 * \brief Parse an event reported by ScanGlobal.
 */
LLA_READERS_STIDSTR_API SSCPScanEvent parseScanEvent(SSCPScanEventType type,
                                                     const ByteVector &data);

LLA_READERS_STIDSTR_API std::vector<SSCPUHFTag> parseUHFTags(const ByteVector &data);

/**
 * \brief Compute the MAC exchanged to verify a proximity check.
 * \param response True for the MAC given by the card, false for the one sent to it.
 */
LLA_READERS_STIDSTR_API ByteVector computeProximityMAC(const ByteVector &key,
                                                       const ByteVector &macData, bool response);
}
}

#endif

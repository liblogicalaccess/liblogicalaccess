/**
 * \file sscpcommands.cpp
 * \brief Commands of SSCP v2 readers.
 */

#include <logicalaccess/plugins/readers/stidstr/commands/sscpcommands.hpp>
#include <logicalaccess/plugins/readers/stidstr/readercardadapters/stidstrreadercardadapter.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <openssl/crypto.h>

#include <algorithm>
#include <thread>

namespace logicalaccess
{
namespace
{
// Every reader accepts at least this length.
const uint32_t DEFAULT_MAX_LENGTH = 264;

enum UploadCommand : uint8_t
{
    UPLOAD_START = 0x01,
    UPLOAD_NEXT  = 0x02,
    UPLOAD_ABORT = 0x05
};

enum UploadCode : uint8_t
{
    UPLOAD_CONTINUE       = 0x03,
    UPLOAD_COOLDOWN       = 0x04,
    UPLOAD_UP_TO_DATE     = 0x07,
    UPLOAD_PROCESSING     = 0x08,
    UPLOAD_ACCEPTED       = 0x09,
    UPLOAD_ACCEPTED_RESET = 0x0A
};

void append(ByteVector &data, uint32_t value, size_t length)
{
    while (length-- > 0)
        data.push_back(static_cast<uint8_t>(value >> (8 * length)));
}

uint32_t readNumber(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == 1 || data.size() == 2 || data.size() == 4,
                              LibLogicalAccessException, "Invalid length for a number.");
    uint32_t value = 0;
    for (uint8_t b : data)
        value = (value << 8) | b;
    return value;
}

/// Checks an answer starting with a number of elements of one byte, and removes this number.
ByteVector readList(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty() && data.size() == 1u + data[0],
                              LibLogicalAccessException, "Invalid length for a list of states.");
    return ByteVector(data.begin() + 1, data.end());
}

uint16_t toResistorSteps(uint32_t ohms)
{
    const uint64_t steps = (static_cast<uint64_t>(ohms) * 3 + 50) / 100; // Steps of 33.3 ohms
    EXCEPTION_ASSERT_WITH_LOG(steps <= 0xFFFF, LibLogicalAccessException,
                              "The resistor value is too high.");
    return static_cast<uint16_t>(steps);
}

std::string getUploadError(uint8_t code)
{
    switch (code)
    {
    case 0x06: return "aborted";
    case 0x10: return "invalid operation";
    case 0x11: return "invalid sequence";
    case 0x12: return "unsupported object type";
    case 0x13: return "invalid length";
    case 0x14: return "too much data";
    case 0x15: return "malformed object";
    case 0x16: return "object not intended for this reader";
    case 0x17: return "version rejected";
    case 0x18: return "invalid signature or integrity";
    case 0x19: return "not allowed in the current state";
    case 0x1A: return "internal error";
    default: return "unknown status " + std::to_string(code);
    }
}
}

SSCPCommands::SSCPCommands(std::shared_ptr<STidSTRReaderCardAdapter> adapter)
    : d_adapter(adapter)
{
}

SSCPDeviceCapabilities SSCPCommands::getDeviceCapabilities()
{
    const ByteVector r = d_adapter->sendCommand(0x0063, ByteVector());
    EXCEPTION_ASSERT_WITH_LOG(r.size() >= 19, LibLogicalAccessException,
                              "The GetDeviceCapabilities response should be 19-byte long.");
    SSCPDeviceCapabilities capabilities;
    std::copy(r.begin(), r.begin() + 3, capabilities.manufacturer.begin());
    capabilities.model = r[3];
    std::copy(r.begin() + 4, r.begin() + 7, capabilities.firmware.begin());
    capabilities.versionMajor = r[7];
    capabilities.versionMinor = r[8];
    capabilities.versionPatch = static_cast<uint16_t>((r[9] << 8) | r[10]);
    capabilities.flags        = 0;
    for (size_t i = 11; i < 19; ++i)
        capabilities.flags = (capabilities.flags << 8) | r[i];
    return capabilities;
}

ByteVector SSCPCommands::getMetadata(uint16_t tag)
{
    ByteVector command;
    append(command, tag, 2);
    try
    {
        return d_adapter->sendCommand(0x006A, command);
    }
    catch (const CardException &e)
    {
        if (e.error_code() != CardException::FUNCTION_NOT_SUPPORTED)
            throw;
        return {};
    }
}

std::string SSCPCommands::getMetadataText(SSCPMetadata tag)
{
    const ByteVector value = getMetadata(static_cast<uint16_t>(tag));
    return std::string(value.begin(), value.end());
}

uint32_t SSCPCommands::getMetadataNumber(SSCPMetadata tag, uint32_t defaultValue)
{
    const ByteVector value = getMetadata(static_cast<uint16_t>(tag));
    return value.empty() ? defaultValue : readNumber(value);
}

uint32_t SSCPCommands::getMaxCommandLength()
{
    return (std::max)(getMetadataNumber(SSCPMetadata::MaxCommandLength, DEFAULT_MAX_LENGTH),
                      DEFAULT_MAX_LENGTH);
}

uint32_t SSCPCommands::getCount(SSCPMetadata tag)
{
    EXCEPTION_ASSERT_WITH_LOG(tag == SSCPMetadata::InputCount ||
                                  tag == SSCPMetadata::OutputCount ||
                                  tag == SSCPMetadata::TamperCount,
                              LibLogicalAccessException, "This metadata is not a count.");
    const ByteVector value = getMetadata(static_cast<uint16_t>(tag));
    if (!value.empty())
        return readNumber(value);

    // Not told: there is one if the reader has the feature.
    const auto capabilities = getDeviceCapabilities();
    bool supported          = false;
    if (tag == SSCPMetadata::InputCount)
        supported = capabilities.has(SSCPCapability::Inputs) ||
                    capabilities.has(SSCPCapability::SupervisedInputs);
    else if (tag == SSCPMetadata::OutputCount)
        supported = capabilities.has(SSCPCapability::Outputs);
    else
        supported = capabilities.has(SSCPCapability::Tamper);
    return supported ? 1 : 0;
}

uint32_t SSCPCommands::pushHostParameter(SSCPHostParameter parameter, uint32_t value)
{
    EXCEPTION_ASSERT_WITH_LOG(parameter != SSCPHostParameter::MaxAnswerLength ||
                                  value >= DEFAULT_MAX_LENGTH,
                              LibLogicalAccessException, "The answer length is too short.");
    ByteVector command(1, static_cast<uint8_t>(parameter));
    append(command, value, 4);
    return readNumber(d_adapter->sendCommand(0x00EA, command));
}

void SSCPCommands::outputColor(SSCPColor color, uint8_t ledDuration, uint8_t buzzerDuration)
{
    d_adapter->sendCommand(0x0050, ByteVector({static_cast<uint8_t>(color), 0, 0, 0, ledDuration,
                                               buzzerDuration}));
}

void SSCPCommands::outputRGB(uint8_t red, uint8_t green, uint8_t blue, uint8_t ledDuration,
                             uint8_t buzzerDuration, bool persistent)
{
    const uint8_t mode = static_cast<uint8_t>(0x80 | (persistent ? 0x40 : 0x00));
    d_adapter->sendCommand(0x0050,
                           ByteVector({mode, red, green, blue, ledDuration, buzzerDuration}));
}

void SSCPCommands::playSequence(SSCPSequence sequence, uint8_t modifiers)
{
    d_adapter->sendCommand(0x006B, ByteVector({modifiers, static_cast<uint8_t>(sequence)}));
}

void SSCPCommands::playSequence(SSCPSequence sequence, SSCPSequence after, uint8_t modifiers)
{
    d_adapter->sendCommand(0x006B, ByteVector({modifiers, static_cast<uint8_t>(sequence),
                                               static_cast<uint8_t>(after)}));
}

void SSCPCommands::showPicture(uint8_t index, uint8_t duration)
{
    EXCEPTION_ASSERT_WITH_LOG(index <= 9, LibLogicalAccessException,
                              "The picture index must be between 0 and 9.");
    d_adapter->sendCommand(0x0078, ByteVector({index, duration}));
}

void SSCPCommands::setTamperConfiguration(const std::vector<SSCPTamper> &tampers)
{
    ByteVector command;
    for (const auto &tamper : tampers)
    {
        EXCEPTION_ASSERT_WITH_LOG(tamper.protection <= 3, LibLogicalAccessException,
                                  "The tamper protection must be between 0 and 3.");
        command.push_back(tamper.enabled ? 0x01 : 0x00);
        command.push_back(tamper.protection);
    }
    d_adapter->sendCommand(0x000B, command);
}

std::vector<SSCPTamper> SSCPCommands::getTamperStates()
{
    const ByteVector r = d_adapter->sendCommand(0x000C, ByteVector());
    EXCEPTION_ASSERT_WITH_LOG(r.size() % 3 == 0, LibLogicalAccessException,
                              "Invalid length for the state of tampers.");
    std::vector<SSCPTamper> tampers;
    for (size_t i = 0; i < r.size(); i += 3)
        tampers.push_back({r[i] != 0, r[i + 1], r[i + 2] != 0});
    return tampers;
}

std::vector<bool> SSCPCommands::getInputStates()
{
    std::vector<bool> states;
    for (uint8_t state : readList(d_adapter->sendCommand(0x002F, ByteVector())))
        states.push_back((state & 0x01) != 0);
    return states;
}

std::vector<SSCPInput> SSCPCommands::getInputStatesEx()
{
    std::vector<SSCPInput> inputs;
    for (uint8_t state : readList(d_adapter->sendCommand(0x006F, ByteVector())))
        inputs.push_back(
            {static_cast<SSCPInputState>(state & 0x07), static_cast<uint8_t>(state >> 3)});
    return inputs;
}

void SSCPCommands::setInputConfiguration(const std::vector<SSCPInputSupervision> &inputs,
                                         uint32_t closedResistor, uint32_t openResistor,
                                         uint32_t faultResistor)
{
    ByteVector command;
    append(command, toResistorSteps(closedResistor), 2);
    append(command, toResistorSteps(openResistor), 2);
    append(command, toResistorSteps(faultResistor), 2);
    for (auto input : inputs)
        command.push_back(static_cast<uint8_t>(input));
    d_adapter->sendCommand(0x006E, command);
}

void SSCPCommands::setRelayConfiguration(const std::vector<SSCPRelayConfiguration> &relays)
{
    ByteVector command;
    for (const auto &relay : relays)
        command.push_back(static_cast<uint8_t>((relay.normallyClosed ? 0x01 : 0x00) |
                                               (relay.save ? 0x02 : 0x00)));
    d_adapter->sendCommand(0x0055, command);
}

void SSCPCommands::relayAction(const std::vector<uint8_t> &durations)
{
    for (uint8_t duration : durations)
        EXCEPTION_ASSERT_WITH_LOG(duration <= 0x7F || duration >= SSCP_RELAY_UNCHANGED,
                                  LibLogicalAccessException, "Invalid relay duration.");
    d_adapter->sendCommand(0x0056, ByteVector(durations.begin(), durations.end()));
}

void SSCPCommands::relayActionEx(const std::vector<SSCPRelayTimer> &relays)
{
    ByteVector command;
    for (const auto &relay : relays)
    {
        EXCEPTION_ASSERT_WITH_LOG(relay.duration <= 0x7FFF ||
                                      relay.duration == SSCP_RELAY_PERMANENT,
                                  LibLogicalAccessException, "Invalid relay duration.");
        command.push_back(relay.relay);
        append(command, relay.duration, 2);
    }
    d_adapter->sendCommand(0x006D, command);
}

std::vector<bool> SSCPCommands::getRelayStates()
{
    std::vector<bool> states;
    for (uint8_t state : readList(d_adapter->sendCommand(0x006C, ByteVector())))
        states.push_back((state & 0x01) != 0);
    return states;
}

SSCPProximityAnswer SSCPCommands::proximityCheckFirst(uint8_t maxDelay, uint8_t measures)
{
    EXCEPTION_ASSERT_WITH_LOG(maxDelay >= 10 &&
                                  (measures == 1 || measures == 4 || measures == 8),
                              LibLogicalAccessException, "Invalid proximity check parameters.");
    STidSTRReaderCardAdapter adapter(STID_PM_NORMAL, STID_CMD_DESFIRE);
    adapter.setDataTransport(d_adapter->getDataTransport());
    // The last byte tells that MAC are calculated by the host.
    const ByteVector r =
        adapter.sendCommand(0x00F2, ByteVector({maxDelay, measures, 0x01}));
    EXCEPTION_ASSERT_WITH_LOG(!r.empty(), LibLogicalAccessException,
                              "Proximity check answer without status.");
    return {static_cast<SSCPProximityStatus>(r[0]), ByteVector(r.begin() + 1, r.end())};
}

ByteVector SSCPCommands::proximityCheckVerify(const ByteVector &mac)
{
    EXCEPTION_ASSERT_WITH_LOG(mac.size() == 8, LibLogicalAccessException,
                              "The proximity check MAC must be 8-byte long.");
    STidSTRReaderCardAdapter adapter(STID_PM_NORMAL, STID_CMD_DESFIRE);
    adapter.setDataTransport(d_adapter->getDataTransport());
    return adapter.sendCommand(0x00F3, mac);
}

bool SSCPCommands::proximityCheck(const ByteVector &macKey, uint8_t maxDelay, uint8_t measures)
{
    const auto answer = proximityCheckFirst(maxDelay, measures);
    if (answer.status != SSCPProximityStatus::InTime)
        return false;

    const ByteVector mac =
        proximityCheckVerify(sscp::computeProximityMAC(macKey, answer.macData, false));
    const ByteVector expected = sscp::computeProximityMAC(macKey, answer.macData, true);
    return mac.size() == expected.size() &&
           CRYPTO_memcmp(&mac[0], &expected[0], expected.size()) == 0;
}

SSCPCommands::UploadStatus SSCPCommands::sendUploadCommand(const ByteVector &command)
{
    const ByteVector r = d_adapter->sendCommand(0x00EB, command);
    EXCEPTION_ASSERT_WITH_LOG(r.size() == 1 || r.size() == 3, LibLogicalAccessException,
                              "Invalid length for an upload status.");
    UploadStatus status = {r[0], std::chrono::milliseconds(0)};
    // Some codes also exist in a variant which allows other commands in the meantime.
    if (status.code == 0x23 || status.code == 0x24 || status.code == 0x27 || status.code == 0x28)
        status.code = static_cast<uint8_t>(status.code - 0x20);
    if (r.size() == 3)
        status.delay = std::chrono::milliseconds((r[1] << 8) | r[2]);
    return status;
}

SSCPUploadResult SSCPCommands::uploadBinary(SSCPObjectType type, const ByteVector &content,
                                            std::chrono::seconds timeout)
{
    EXCEPTION_ASSERT_WITH_LOG(!content.empty() && content.size() <= 0xFFFFFFFF,
                              LibLogicalAccessException, "Invalid size for a binary object.");
    const size_t maxLength = (std::min)(getMaxCommandLength(), static_cast<uint32_t>(0xFF00)); // Frame overhead

    ByteVector command({UPLOAD_START, static_cast<uint8_t>(type)});
    append(command, static_cast<uint32_t>(content.size()), 4);
    size_t offset = 0;
    bool wait     = false; // The reader wants nothing but to be asked again
    auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;)
    {
        if (!wait && offset < content.size())
        {
            const size_t length =
                (std::min)(maxLength - command.size(), content.size() - offset);
            command.insert(command.end(), content.begin() + offset,
                           content.begin() + offset + length);
            offset += length;
            deadline = std::chrono::steady_clock::now() + timeout;
        }

        const UploadStatus status = sendUploadCommand(command);
        std::this_thread::sleep_for(status.delay);
        switch (status.code)
        {
        case UPLOAD_CONTINUE: wait = false; break;
        case UPLOAD_COOLDOWN:
        case UPLOAD_PROCESSING: wait = true; break;
        case UPLOAD_UP_TO_DATE:
            sendUploadCommand({UPLOAD_ABORT});
            return SSCPUploadResult::AlreadyUpToDate;
        case UPLOAD_ACCEPTED: return SSCPUploadResult::Accepted;
        case UPLOAD_ACCEPTED_RESET: return SSCPUploadResult::AcceptedAndReset;
        default:
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "Upload rejected by the reader: " +
                                         getUploadError(status.code) + ".");
        }

        if (wait || offset == content.size())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                sendUploadCommand({UPLOAD_ABORT});
                THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                         "The reader never finished the upload.");
            }
            if (status.delay.count() == 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        command.assign(1, UPLOAD_NEXT);
    }
}

ByteVector SSCPCommands::manufacturerCommand(const std::array<uint8_t, 3> &manufacturer,
                                             const ByteVector &command)
{
    ByteVector data(manufacturer.begin(), manufacturer.end());
    data.insert(data.end(), command.begin(), command.end());
    return d_adapter->sendCommand(0x00EE, data);
}
}

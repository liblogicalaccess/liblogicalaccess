/**
 * \file sscpcommands.hpp
 * \brief Commands of SSCP v2 readers.
 */

#ifndef LOGICALACCESS_SSCPCOMMANDS_HPP
#define LOGICALACCESS_SSCPCOMMANDS_HPP

#include <logicalaccess/plugins/readers/stidstr/sscp.hpp>
#include <logicalaccess/plugins/readers/stidstr/stidstr_fwd.hpp>

#include <chrono>
#include <memory>

namespace logicalaccess
{
/**
 * \brief The commands of the SSCP v2 protocol which are not about reading cards.
 *
 * Except when noted otherwise, a CardException is thrown if the reader refuses the command.
 * Its type is FUNCTION_NOT_SUPPORTED if the reader does not know it.
 */
class LLA_READERS_STIDSTR_API SSCPCommands
{
  public:
    explicit SSCPCommands(std::shared_ptr<STidSTRReaderCardAdapter> adapter);

    // Discovery

    /**
     * \brief Get what the reader is and supports, from version 2.1.4 of the protocol.
     */
    SSCPDeviceCapabilities getDeviceCapabilities();

    /**
     * \brief Get a metadata, from version 2.2.0 of the protocol.
     * \return The raw value, empty if the reader does not have it or is too old.
     */
    ByteVector getMetadata(uint16_t tag);

    std::string getMetadataText(SSCPMetadata tag);

    uint32_t getMetadataNumber(SSCPMetadata tag, uint32_t defaultValue);

    /**
     * \brief Get the longest command data the reader accepts.
     */
    uint32_t getMaxCommandLength();

    /**
     * \brief Get the number of inputs (InputCount), outputs or tampers of the reader.
     */
    uint32_t getCount(SSCPMetadata tag);

    /**
     * \brief Tell a parameter of the host to the reader, until its next reset.
     * \return The value the reader really uses.
     */
    uint32_t pushHostParameter(SSCPHostParameter parameter, uint32_t value);

    // User feedback. Durations are multiples of 100 ms, 0xFF being permanent.

    void outputColor(SSCPColor color, uint8_t ledDuration, uint8_t buzzerDuration);

    void outputRGB(uint8_t red, uint8_t green, uint8_t blue, uint8_t ledDuration,
                   uint8_t buzzerDuration, bool persistent = false);

    /**
     * \brief Play a sequence until told otherwise.
     * \param modifiers A combination of SSCPSequenceModifier.
     */
    void playSequence(SSCPSequence sequence, uint8_t modifiers = 0);

    /**
     * \brief Play a sequence, then another one until told otherwise.
     */
    void playSequence(SSCPSequence sequence, SSCPSequence after, uint8_t modifiers = 0);

    /**
     * \brief Show a picture stored in the reader.
     * \param index The picture index, from 0 to 9.
     * \param duration The duration, multiple of 500 ms.
     */
    void showPicture(uint8_t index, uint8_t duration);

    // Tampers, inputs and outputs

    void setTamperConfiguration(const std::vector<SSCPTamper> &tampers);

    std::vector<SSCPTamper> getTamperStates();

    /**
     * \brief Get whether each input is open.
     */
    std::vector<bool> getInputStates();

    /**
     * \brief Get the state of supervised inputs. Clears their notifications.
     */
    std::vector<SSCPInput> getInputStatesEx();

    /**
     * \brief Configure the supervision of every input.
     * Resistor values are in ohms.
     */
    void setInputConfiguration(const std::vector<SSCPInputSupervision> &inputs,
                               uint32_t closedResistor, uint32_t openResistor,
                               uint32_t faultResistor = 0);

    void setRelayConfiguration(const std::vector<SSCPRelayConfiguration> &relays);

    /**
     * \brief Activate every relay for a duration in seconds, up to 0x7F, or SSCP_RELAY_*.
     */
    void relayAction(const std::vector<uint8_t> &durations);

    /**
     * \brief Activate some relays.
     */
    void relayActionEx(const std::vector<SSCPRelayTimer> &relays);

    /**
     * \brief Get whether each relay is active.
     */
    std::vector<bool> getRelayStates();

    // Proximity check, to be used during an authentication with the card

    /**
     * \brief Measure the response time of the card.
     * \param maxDelay The longest delay a relay attack may add, multiple of 10 us (from 10).
     * \param measures The number of measures: 1, 4 or 8.
     */
    SSCPProximityAnswer proximityCheckFirst(uint8_t maxDelay = 50, uint8_t measures = 4);

    /**
     * \brief Give the host MAC and get the one of the card.
     */
    ByteVector proximityCheckVerify(const ByteVector &mac);

    /**
     * \brief Run the whole proximity check.
     * \param macKey The session MAC key of the card, or its proximity check key.
     * \return True if the card is close and genuine.
     */
    bool proximityCheck(const ByteVector &macKey, uint8_t maxDelay = 50, uint8_t measures = 4);

    // Management

    /**
     * \brief Upload a binary object, such as a firmware.
     * \param timeout How long the reader can keep us waiting without any progress.
     * Throws if the reader rejects it.
     */
    SSCPUploadResult uploadBinary(SSCPObjectType type, const ByteVector &content,
                                  std::chrono::seconds timeout = std::chrono::seconds(300));

    /**
     * \brief Send a manufacturer specific command.
     * \param manufacturer The IEEE identifier of the manufacturer.
     */
    ByteVector manufacturerCommand(const std::array<uint8_t, 3> &manufacturer,
                                   const ByteVector &command);

  private:
    struct UploadStatus
    {
        uint8_t code;
        std::chrono::milliseconds delay;
    };

    UploadStatus sendUploadCommand(const ByteVector &command);

    std::shared_ptr<STidSTRReaderCardAdapter> d_adapter;
};
}

#endif

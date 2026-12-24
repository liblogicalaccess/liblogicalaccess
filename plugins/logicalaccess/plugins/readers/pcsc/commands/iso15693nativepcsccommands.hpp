/**
 * \file iso15693nativepcsccommands.hpp
 * \brief ISO 15693 commands for PC/SC readers that pass the card's own commands.
 */

#ifndef LOGICALACCESS_ISO15693NATIVEPCSCCOMMANDS_HPP
#define LOGICALACCESS_ISO15693NATIVEPCSCCOMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693pcsccommands.hpp>

namespace logicalaccess
{
/**
 * \brief Base class of the commands for the readers that pass ISO 15693-3 frames to the
 * card. The blocks are read and written with the commands of the reader.
 */
class LLA_READERS_PCSC_API ISO15693NativePCSCCommands : public ISO15693PCSCCommands
{
  public:
    explicit ISO15693NativePCSCCommands(std::string ct);

    void stayQuiet() override;
    void lockBlock(size_t block) override;
    void writeAFI(size_t afi) override;
    void lockAFI() override;
    void writeDSFID(size_t dsfid) override;
    void lockDSFID() override;

    /**
     * \brief Get the system information. The memory size of the chips known not to support
     * this command comes from their identifier.
     */
    SystemInformation getSystemInformation() override;

    unsigned char getSecurityStatus(size_t block) override;

    ByteVector sendCustomCommand(unsigned char command, unsigned char manufacturer,
                                 const ByteVector &parameters = {}, bool option = false,
                                 bool addressed = true) override;

  protected:
    /**
     * \brief Pass a frame to the card through the reader.
     * \param frame The frame: the flags, the command, then its parameters. No CRC.
     */
    virtual ISO7816Response sendFrame(const ByteVector &frame) = 0;

    /**
     * \brief Get the identifier of the card, as in the ISO 15693-3 frames: E0h is last.
     */
    ByteVector getUID();

    /**
     * \brief Send a command to the card, and to this card only.
     * \param uid The identifier of the card.
     * \param command The command code.
     * \param parameters What follows the identifier in the command.
     * \param option The option flag of the command.
     * \return The answer of the card. The reader can have removed its flags.
     */
    ByteVector exchange(const ByteVector &uid, unsigned char command,
                        const ByteVector &parameters = {}, bool option = false);

  private:
    /** \brief Send a frame, and check the answer of the card. */
    ByteVector exchangeFrame(const ByteVector &frame);

    /**
     * \brief Read the memory size of the cards with more than 256 blocks. Nothing changes if
     * the card doesn't give it.
     */
    void readExtendedMemorySize(const ByteVector &uid, SystemInformation &info);

    /** \brief Send a command that writes or locks something. */
    void change(unsigned char command, const ByteVector &parameters = {});
};
}

#endif /* LOGICALACCESS_ISO15693NATIVEPCSCCOMMANDS_HPP */

/**
 * \file desfirefixedappiso7816commands.hpp
 * \brief Commands of the cards which work like a DESFire EV2, but with a single application
 * created in factory (DESFire Light, NTAG DNA).
 */

#ifndef LOGICALACCESS_DESFIREFIXEDAPPISO7816COMMANDS_HPP
#define LOGICALACCESS_DESFIREFIXEDAPPISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/desfire/desfirefixedappchip.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>

namespace logicalaccess
{
/**
 * \brief The secure messaging of DESFire EV2, with what is different in these cards:
 * - the application is selected by its ISO name,
 * - the data commands have the instruction codes of ISO 7816,
 * - a data command and its answer are not split in several frames.
 *
 * The commands of DESFire EV2 which create or delete an application throw, as the card refuses
 * them.
 */
class LLA_READERS_ISO7816_API DESFireFixedAppISO7816Commands : public DESFireEV2ISO7816Commands
#ifndef SWIG
    ,
                                                               public DESFireFixedAppCommands
#endif
{
  public:
    using DESFireEV2ISO7816Commands::getKeyVersion;

    explicit DESFireFixedAppISO7816Commands(const std::string &cmd_type);

    /**
     * \brief Select the application, or the card level if the identifier is 0.
     * \param aid 0 or DESFIRE_FIXED_APPLICATION_AID.
     */
    void selectApplication(unsigned int aid) override;

    void selectApplication(unsigned int aid1, unsigned int aid2) override;

    /**
     * \brief Read a file.
     * \param length The length to read, 0 to read until the end of the file.
     */
    ByteVector readData(unsigned char fileno, unsigned int offset, unsigned int length,
                        EncryptionMode mode) override;

    void writeData(unsigned char fileno, unsigned int offset, const ByteVector &data,
                   EncryptionMode mode) override;

    void enableRandomID() override;

    void setFailedAuthenticationLimit(bool enabled, std::uint16_t limit,
                                      std::uint16_t decrement) override;

    void setStrongBackModulation(bool strong) override;

    bool performECCOriginalityCheck() override;

#ifndef SWIG
    std::shared_ptr<Chip> getChip() const override
    {
        return DESFireEV2ISO7816Commands::getChip();
    }

    std::shared_ptr<ReaderCardAdapter> getReaderCardAdapter() const override
    {
        return DESFireEV2ISO7816Commands::getReaderCardAdapter();
    }
#endif

  protected:
    /**
     * \brief The key of NXP which signs the identifier of the genuine cards.
     * \return The uncompressed point, on secp224r1.
     */
    virtual ByteVector getOriginalityKey() const = 0;

    bool isAuthenticated() const;

    /**
     * \brief Send a command in full mode, or in clear if not authenticated.
     * \param header The start of the data, never encrypted.
     * \param data The rest of the data.
     * \param mode Another mode, for the commands that use the one of a file.
     * \return The answer in clear.
     */
    ByteVector transmitProtected(unsigned char cmd, const ByteVector &header,
                                 const ByteVector &data, EncryptionMode mode = CM_ENCRYPT);

    /**
     * \brief Change a setting of the card.
     */
    void setCardConfiguration(unsigned char option, const ByteVector &data);

    size_t getWriteFrameLength() const override;

    unsigned char getCardInstruction(unsigned char cmd) const override;

    ISO7816Response handleReadCmd(unsigned char cmd, const ByteVector &data,
                                  EncryptionMode mode) override;

    ByteVector handleReadData(unsigned char err, const ByteVector &firstMsg,
                              unsigned int length, EncryptionMode mode) override;

    void handleWriteData(unsigned char cmd, const ByteVector &parameters, const ByteVector &data,
                         EncryptionMode mode) override;
};
}

#endif /* LOGICALACCESS_DESFIREFIXEDAPPISO7816COMMANDS_HPP */

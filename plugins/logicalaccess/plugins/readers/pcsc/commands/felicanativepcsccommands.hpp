/**
 * \file felicanativepcsccommands.hpp
 * \brief FeliCa native commands for PC/SC readers.
 */

#ifndef LOGICALACCESS_FELICANATIVEPCSCCOMMANDS_HPP
#define LOGICALACCESS_FELICANATIVEPCSCCOMMANDS_HPP

#include <logicalaccess/plugins/cards/felica/felicacommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

namespace logicalaccess
{
/**
 * \brief Sends the FeliCa card's own commands, for readers that can pass them to the card.
 */
class LLA_READERS_PCSC_API FeliCaNativePCSCCommands : public FeliCaCommands
{
  public:
    explicit FeliCaNativePCSCCommands(std::string ct);

    std::vector<unsigned short> getSystemCodes() override;

    std::vector<unsigned short>
    requestServices(const std::vector<unsigned short> &codes) override;

    unsigned char requestResponse() override;

    /**
     * \brief Read blocks of a service.
     * \param codes The service code. Only one can be used at once.
     * \param blocks The blocks to read.
     */
    ByteVector read(const std::vector<unsigned short> &codes,
                    const std::vector<unsigned short> &blocks) override;

    /**
     * \brief Write blocks of a service.
     * \param codes The service code. Only one can be used at once.
     * \param blocks The blocks to write.
     * \param data The data to write. The last block is completed with zeros.
     */
    void write(const std::vector<unsigned short> &codes,
               const std::vector<unsigned short> &blocks,
               const ByteVector &data) override;

  protected:
    std::shared_ptr<PCSCReaderCardAdapter> getPCSCReaderCardAdapter() const
    {
        return std::dynamic_pointer_cast<PCSCReaderCardAdapter>(getReaderCardAdapter());
    }

    /**
     * \brief Pass a frame to the card through the reader.
     * \param frame The frame: its length, itself included, then the command. No CRC.
     * \return The answer of the card, in the same format.
     */
    virtual ByteVector sendFrame(const ByteVector &frame) = 0;

  private:
    /**
     * \brief Send a command to the card.
     * \param command The command code.
     * \param parameters What follows the IDm of the card.
     * \param minimumSize The minimum size of the answer.
     * \return The answer, from what follows the IDm.
     */
    ByteVector exchange(unsigned char command, const ByteVector &parameters,
                        size_t minimumSize);
};
}

#endif /* LOGICALACCESS_FELICANATIVEPCSCCOMMANDS_HPP */

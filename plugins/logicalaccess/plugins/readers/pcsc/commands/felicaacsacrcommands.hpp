/**
 * \file felicaacsacrcommands.hpp
 * \brief FeliCa commands for ACS ACR readers.
 */

#ifndef LOGICALACCESS_FELICAACSACRCOMMANDS_HPP
#define LOGICALACCESS_FELICAACSACRCOMMANDS_HPP

#include <logicalaccess/plugins/cards/felica/felicacommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>

namespace logicalaccess
{
#define CMD_FELICAACSACR "FeliCaACSACR"

/**
 * \brief The FeliCa commands for ACS ACR readers. They send the card's own commands
 * through the Data Exchange command of the reader.
 */
class LLA_READERS_PCSC_API FeliCaACSACRCommands : public FeliCaCommands
{
  public:
    FeliCaACSACRCommands();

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

  private:
    std::shared_ptr<PCSCReaderCardAdapter> getPCSCReaderCardAdapter() const
    {
        return std::dynamic_pointer_cast<PCSCReaderCardAdapter>(getReaderCardAdapter());
    }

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

#endif /* LOGICALACCESS_FELICAACSACRCOMMANDS_HPP */

/**
* \file felicaspringcardcommands.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief FeliCa SpringCard card.
*/

#ifndef LOGICALACCESS_FELICASPRINGCARDCOMMANDS_HPP
#define LOGICALACCESS_FELICASPRINGCARDCOMMANDS_HPP

#include <logicalaccess/plugins/readers/pcsc/commands/felicanativepcsccommands.hpp>

#include <string>
#include <vector>
#include <iostream>

namespace logicalaccess
{
#define CMD_FELICASPRINGCARD "FeliCaSpringCard"

/**
* \brief The FeliCa card provider class for SpringCard reader. It reads and writes with
* the commands of the reader, and sends the others directly to the card.
*/
class LLA_READERS_PCSC_API FeliCaSpringCardCommands : public FeliCaNativePCSCCommands
{
  public:
    /**
    * \brief Constructor.
    */
    FeliCaSpringCardCommands();

    explicit FeliCaSpringCardCommands(std::string);

    /**
    * \brief Destructor.
    */
    virtual ~FeliCaSpringCardCommands();

    /**
    * \brief Read data from the chip.
    * \param codes Service / Area codes list.
    * \param blocks Blocks list.
    * \return Data read.
    */
    ByteVector read(const std::vector<unsigned short> &codes,
                    const std::vector<unsigned short> &blocks) override;

    /**
    * \brief Write data to the chip.
    * \param codes The service code. Only one can be used at once.
    * \param blocks Blocks list.
    * \param data Data to write. The last block is completed with zeros.
    */
    void write(const std::vector<unsigned short> &codes,
               const std::vector<unsigned short> &blocks,
               const ByteVector &data) override;

    ByteVector readAtOnce(unsigned short code,
                          const std::vector<unsigned short> &blocks) override;

    void writeAtOnce(unsigned short code, const std::vector<unsigned short> &blocks,
                     const ByteVector &data) override;

  protected:
    ByteVector sendFrame(const ByteVector &frame) override;
};
}

#endif /* LOGICALACCESS_FELICASPRINGCARDCOMMANDS_HPP */

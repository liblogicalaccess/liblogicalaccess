/**
 * \file ntag424dnaiso7816commands.hpp
 * \brief Commands of the NTAG 424 DNA and NTAG 424 DNA TagTamper.
 */

#ifndef LOGICALACCESS_NTAG424DNAISO7816COMMANDS_HPP
#define LOGICALACCESS_NTAG424DNAISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/ntagdna/ntag424dnacommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/ntagdnaiso7816commands.hpp>

namespace logicalaccess
{
#define CMD_NTAG424DNAISO7816 "NTAG424DNAISO7816"

class LLA_READERS_ISO7816_API NTAG424DNAISO7816Commands : public NTAGDNAISO7816Commands
#ifndef SWIG
    ,
                                                          public NTAG424DNACommands
#endif
{
  public:
    NTAG424DNAISO7816Commands();

    /**
     * \brief Get the files. The card has no command for that, but always has the same ones.
     */
    ByteVector getFileIDs() override;

    TagTamperStatus getTagTamperStatus() override;

#ifndef SWIG
    std::shared_ptr<Chip> getChip() const override
    {
        return NTAGDNAISO7816Commands::getChip();
    }

    std::shared_ptr<ReaderCardAdapter> getReaderCardAdapter() const override
    {
        return NTAGDNAISO7816Commands::getReaderCardAdapter();
    }
#endif
};
}

#endif /* LOGICALACCESS_NTAG424DNAISO7816COMMANDS_HPP */

/**
 * \file ntagdnaiso7816commands.hpp
 * \brief Commands common to the NTAG DNA tags.
 */

#ifndef LOGICALACCESS_NTAGDNAISO7816COMMANDS_HPP
#define LOGICALACCESS_NTAGDNAISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/ntagdna/ntagdnacommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfirefixedappiso7816commands.hpp>

namespace logicalaccess
{
class LLA_READERS_ISO7816_API NTAGDNAISO7816Commands : public DESFireFixedAppISO7816Commands
#ifndef SWIG
    ,
                                                       public NTAGDNACommands
#endif
{
  public:
    using DESFireFixedAppISO7816Commands::changeFileSettings;

    explicit NTAGDNAISO7816Commands(const std::string &cmd_type);

    void changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                            const DESFireAccessRights &accessRights,
                            const SDMConfiguration &sdm) override;

    std::uint32_t getSDMReadCounter(unsigned char fileno) override;

#ifndef SWIG
    std::shared_ptr<Chip> getChip() const override
    {
        return DESFireFixedAppISO7816Commands::getChip();
    }

    std::shared_ptr<ReaderCardAdapter> getReaderCardAdapter() const override
    {
        return DESFireFixedAppISO7816Commands::getReaderCardAdapter();
    }
#endif

  protected:
    ByteVector getOriginalityKey() const override;
};
}

#endif /* LOGICALACCESS_NTAGDNAISO7816COMMANDS_HPP */

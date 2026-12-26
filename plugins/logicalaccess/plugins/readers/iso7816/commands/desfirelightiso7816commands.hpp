/**
 * \file desfirelightiso7816commands.hpp
 * \brief Commands of the MIFARE DESFire Light.
 */

#ifndef LOGICALACCESS_DESFIRELIGHTISO7816COMMANDS_HPP
#define LOGICALACCESS_DESFIRELIGHTISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/desfire/desfirelightcommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfirefixedappiso7816commands.hpp>

namespace logicalaccess
{
#define CMD_DESFIRELIGHTISO7816 "DESFireLightISO7816"

class LLA_READERS_ISO7816_API DESFireLightISO7816Commands : public DESFireFixedAppISO7816Commands
#ifndef SWIG
    ,
                                                            public DESFireLightCommands
#endif
{
  public:
    DESFireLightISO7816Commands();

    void updateRecord(unsigned char fileno, unsigned int recordNo, unsigned int offset,
                      const ByteVector &data, EncryptionMode mode) override;

    void deleteTransactionMACFile(unsigned char fileno) override;

    void renameApplication(const ByteVector &dfName, unsigned short isoFID) override;

    void renameFiles(const std::vector<DESFireLightFileName> &files) override;

    void configureValueFile(const DESFireLightValueFile &settings) override;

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

#endif /* LOGICALACCESS_DESFIRELIGHTISO7816COMMANDS_HPP */

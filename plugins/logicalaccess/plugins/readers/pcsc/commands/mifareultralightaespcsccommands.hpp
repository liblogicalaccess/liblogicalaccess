/**
 * \file mifareultralightaespcsccommands.hpp
 * \brief Mifare Ultralight AES commands for PC/SC readers.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTAESPCSCCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTAESPCSCCOMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaescommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightev1pcsccommands.hpp>

namespace logicalaccess
{
/**
 * \brief The Mifare Ultralight AES commands for PC/SC readers.
 *
 * With secure messaging, the pages are read and written with raw commands: the reader
 * doesn't know how to add the MAC.
 *
 * \tparam CCommands The Ultralight C commands of the reader.
 */
template <typename CCommands>
class MifareUltralightAESPCSCCommands
    : public MifareUltralightRawPCSCCommands<CCommands, MifareUltralightAESCommands>
{
  public:
    ByteVector readPage(int page) override
    {
        return this->hasSecureSession() ? this->readProtectedPages(page)
                                        : MifareUltralightPCSCCommands::readPage(page);
    }

    void writePage(int page, const ByteVector &buf) override
    {
        if (this->hasSecureSession())
            this->writeProtectedPage(page, buf);
        else
            MifareUltralightPCSCCommands::writePage(page, buf);
    }

  protected:
    void startExchanges() override { this->startSession(); }

    void stopExchanges() override { this->stopSession(); }
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTAESPCSCCOMMANDS_HPP */

/**
 * \file mifareultralightev1pcsccommands.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x PC/SC commands.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1PCSCCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1PCSCCOMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightpcsccommands.hpp>

namespace logicalaccess
{
/**
 * \brief The Mifare Ultralight EV1 and NTAG21x commands for PC/SC readers.
 *
 * \tparam CCommands The Ultralight C commands of the reader: they already know how to
 * pass a raw command to the card.
 */
template <typename CCommands>
class MifareUltralightEV1PCSCCommands : public MifareUltralightPCSCCommands,
                                        public MifareUltralightEV1Commands
{
  public:
    ByteVector sendRawCommand(const ByteVector &data) override
    {
        Channel channel;
        channel.setReaderCardAdapter(getReaderCardAdapter());

        channel.startGenericSession();
        ByteVector answer;
        try
        {
            answer = channel.sendGenericCommand(data).getData();
        }
        catch (const std::exception &)
        {
            channel.stopGenericSession();
            throw;
        }
        channel.stopGenericSession();
        return answer;
    }

  private:
    struct Channel : public CCommands
    {
        using CCommands::sendGenericCommand;
        using CCommands::startGenericSession;
        using CCommands::stopGenericSession;
    };
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTEV1PCSCCOMMANDS_HPP */

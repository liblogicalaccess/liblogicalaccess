/**
 * \file mifareultralightev1pcsccommands.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x PC/SC commands.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTEV1PCSCCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTEV1PCSCCOMMANDS_HPP

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1commands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightpcsccommands.hpp>

#include <memory>

namespace logicalaccess
{
/**
 * \brief The commands of a card that needs raw ones, for PC/SC readers.
 *
 * \tparam CCommands The Ultralight C commands of the reader: they already know how to
 * pass a raw command to the card.
 * \tparam CardCommands The commands of the card, based on MifareUltralightRawCommands.
 */
template <typename CCommands, typename CardCommands>
class MifareUltralightRawPCSCCommands : public MifareUltralightPCSCCommands,
                                        public CardCommands
{
  public:
    ByteVector sendRawCommand(const ByteVector &data) override
    {
        const Session session(*this);
        return d_channel->sendGenericCommand(data).getData();
    }

  protected:
    /// The reader leaves the card alone as long as a session exists. They can be nested.
    void startSession()
    {
        if (d_sessions == 0)
        {
            const auto channel = std::make_shared<Channel>();
            channel->setReaderCardAdapter(getReaderCardAdapter());
            channel->startGenericSession();
            d_channel = channel;
        }
        ++d_sessions;
    }

    void stopSession()
    {
        if (--d_sessions != 0)
            return;
        const auto channel = d_channel;
        d_channel.reset();
        try
        {
            channel->stopGenericSession();
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::WARNINGS) << "Can't end the session of raw commands: " << e.what();
        }
    }

  private:
    struct Channel : public CCommands
    {
        using CCommands::sendGenericCommand;
        using CCommands::startGenericSession;
        using CCommands::stopGenericSession;
    };

    class Session
    {
      public:
        explicit Session(MifareUltralightRawPCSCCommands &commands)
            : d_commands(commands)
        {
            d_commands.startSession();
        }
        ~Session() { d_commands.stopSession(); }
        Session(const Session &) = delete;
        Session &operator=(const Session &) = delete;

      private:
        MifareUltralightRawPCSCCommands &d_commands;
    };

    std::shared_ptr<Channel> d_channel;
    int d_sessions = 0;
};

/**
 * \brief The Mifare Ultralight EV1 and NTAG21x commands for PC/SC readers.
 */
template <typename CCommands>
using MifareUltralightEV1PCSCCommands =
    MifareUltralightRawPCSCCommands<CCommands, MifareUltralightEV1Commands>;
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTEV1PCSCCOMMANDS_HPP */

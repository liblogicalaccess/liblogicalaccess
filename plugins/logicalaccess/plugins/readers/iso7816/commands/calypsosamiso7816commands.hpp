/**
 * \file calypsosamiso7816commands.hpp
 * \brief Calypso SAM ISO7816 commands.
 */

#ifndef LOGICALACCESS_CALYPSOSAMISO7816COMMANDS_HPP
#define LOGICALACCESS_CALYPSOSAMISO7816COMMANDS_HPP

#include <logicalaccess/plugins/cards/calypso/calypsosamcommands.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{
#define CMD_CALYPSOSAMISO7816 "CalypsoSAMISO7816"

/**
 * \brief The Calypso SAM commands, for a SAM in an ISO7816 reader.
 */
class LLA_READERS_ISO7816_API CalypsoSAMISO7816Commands : public CalypsoSAMCommands
{
  public:
    CalypsoSAMISO7816Commands();

    void selectDiversifier(const ByteVector &diversifier) override;

    ByteVector getChallenge(unsigned char length) override;

    void digestInit(bool extendedMode, unsigned char kif, unsigned char kvc,
                    const ByteVector &data) override;

    void digestUpdate(const ByteVector &data) override;

    ByteVector digestClose(unsigned char length) override;

    bool digestAuthenticate(const ByteVector &signature) override;

  private:
    ISO7816Response send(unsigned char ins, unsigned char p1, unsigned char p2,
                         const ByteVector &data);
    ByteVector receive(unsigned char ins, unsigned char length);
    unsigned char getClassByte() const;
    std::shared_ptr<ISO7816ReaderCardAdapter> getAdapter() const;
};
}

#endif /* LOGICALACCESS_CALYPSOSAMISO7816COMMANDS_HPP */

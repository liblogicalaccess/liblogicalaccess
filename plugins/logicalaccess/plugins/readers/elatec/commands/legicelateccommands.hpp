/**
 * \file legicelateccommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic commands for the Elatec TWN4.
 */

#ifndef LOGICALACCESS_LEGICELATECCOMMANDS_HPP
#define LOGICALACCESS_LEGICELATECCOMMANDS_HPP

#include <logicalaccess/plugins/cards/legicprime/legiccommands.hpp>
#include <logicalaccess/plugins/readers/elatec/lla_readers_elatec_api.hpp>

namespace logicalaccess
{
#define CMD_LEGICELATEC "LegicElatec"

/**
 * \brief The access to the LEGIC chip of a TWN4 LEGIC, with the Simple Protocol. The other
 * models reject these commands.
 *
 * Only the exchange with the LEGIC chip is available, not the segment functions.
 */
class LLA_READERS_ELATEC_API LegicElatecCommands : public LegicCommands
{
  public:
    LegicElatecCommands();

    /**
     * \brief Exchange a command with the LEGIC chip.
     * \param command The command, without its length and its CRC: the reader adds them.
     * \param timeout The timeout given to the reader, in milliseconds.
     * \return The answer, as the reader gives it.
     */
    ByteVector transceive(const ByteVector &command,
                          unsigned int timeout = 3000) override;
};
}

#endif

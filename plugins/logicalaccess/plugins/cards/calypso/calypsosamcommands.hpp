/**
 * \file calypsosamcommands.hpp
 * \brief Calypso SAM commands.
 */

#ifndef LOGICALACCESS_CALYPSOSAMCOMMANDS_HPP
#define LOGICALACCESS_CALYPSOSAMCOMMANDS_HPP

#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/cards/calypso/lla_cards_calypso_api.hpp>

namespace logicalaccess
{
#define CMD_CALYPSOSAM "CalypsoSAM"

/**
 * \brief The Calypso SAM commands used by the secure sessions.
 *
 * The SAM computes the signature of the reader and checks the one of the card. Both sign the
 * data exchanged with the card: its digest.
 */
class LLA_CARDS_CALYPSO_API CalypsoSAMCommands : public Commands
{
  public:
    CalypsoSAMCommands()
        : Commands(CMD_CALYPSOSAM)
    {
    }

    explicit CalypsoSAMCommands(std::string ct)
        : Commands(ct)
    {
    }

    /**
     * \brief Set the serial number of the card, to diversify the keys.
     * \param diversifier The serial number, on 4 or 8 bytes.
     */
    virtual void selectDiversifier(const ByteVector &diversifier) = 0;

    /**
     * \brief Get the random number of the reader for a session.
     * \param length 4, or 8 for the extended mode.
     */
    virtual ByteVector getChallenge(unsigned char length) = 0;

    /**
     * \brief Start the digest of a session.
     * \param extendedMode Is the session in extended mode?
     * \param kif Type of the key.
     * \param kvc Version of the key.
     * \param data The answer of the card to the opening of the session.
     */
    virtual void digestInit(bool extendedMode, unsigned char kif, unsigned char kvc,
                            const ByteVector &data) = 0;

    /**
     * \brief Add a command, or an answer, to the digest.
     */
    virtual void digestUpdate(const ByteVector &data) = 0;

    /**
     * \brief End the digest.
     * \param length The size of the signature: 4, or 8 in extended mode.
     * \return The signature of the reader.
     */
    virtual ByteVector digestClose(unsigned char length) = 0;

    /**
     * \brief Check the signature of the card.
     * \return False if it is wrong.
     */
    virtual bool digestAuthenticate(const ByteVector &signature) = 0;
};
}

#endif /* LOGICALACCESS_CALYPSOSAMCOMMANDS_HPP */

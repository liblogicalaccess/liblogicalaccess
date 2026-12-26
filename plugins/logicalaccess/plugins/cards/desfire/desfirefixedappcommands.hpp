/**
 * \file desfirefixedappcommands.hpp
 * \brief Commands of the cards which work like a DESFire EV2, but with a single application
 * created in factory (DESFire Light, NTAG DNA).
 */

#ifndef LOGICALACCESS_DESFIREFIXEDAPPCOMMANDS_HPP
#define LOGICALACCESS_DESFIREFIXEDAPPCOMMANDS_HPP

#include <cstdint>

#include <logicalaccess/cards/icommands.hpp>
#include <logicalaccess/plugins/cards/desfire/lla_cards_desfire_api.hpp>

namespace logicalaccess
{
/**
 * \brief The identifier that this library gives to the single application of the card.
 *
 * The card itself only knows the application by its ISO name. The identifier 0 is still the
 * card level, as with the other DESFire.
 */
constexpr unsigned int DESFIRE_FIXED_APPLICATION_AID = 0x000001;

/**
 * \brief Settings of the cards with a single application.
 *
 * All of them require to be authenticated with the key 0, and are kept after a reset.
 */
class LLA_CARDS_DESFIRE_API DESFireFixedAppCommands : public ICommands
{
  public:
    /**
     * \brief Make the card show a random identifier.
     * \warning This can't be undone. Once enabled, the identifier of the card is only given by
     * getCardUID(), after an authentication.
     */
    virtual void enableRandomID() = 0;

    /**
     * \brief Set the limit of failed authentications.
     * \param enabled Whether the card counts the failed authentications.
     * \param limit The number of failures which disables the key for good. Not null.
     * \param decrement What a successful authentication removes from the counter.
     */
    virtual void setFailedAuthenticationLimit(bool enabled, std::uint16_t limit,
                                              std::uint16_t decrement) = 0;

    /**
     * \brief Choose between the strong back modulation and the standard one.
     */
    virtual void setStrongBackModulation(bool strong) = 0;
};
}

#endif /* LOGICALACCESS_DESFIREFIXEDAPPCOMMANDS_HPP */

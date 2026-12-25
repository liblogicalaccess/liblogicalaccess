#pragma once

#include <logicalaccess/plugins/cards/desfire/desfireev1commands.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816commands.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816response.hpp>

#include <cstdint>
#include <functional>

namespace logicalaccess
{

/**
 * \brief The authentication command to use.
 */
enum class DESFireAuthenticationMode
{
    Legacy,
    EV1NativeISO,
    EV1NativeAES,
    ISO7816,
    EV2First,
    DUOXFirst,
    DUOXNonFirst
};

/**
 * \brief The details of an authentication. See DESFireKeyAuthentication.
 */
struct DESFireAuthenticationOptions
{
    DESFireISOAlgorithm algorithm = DF_ALG_BY_CONTEXT;
    bool isPiccMasterKey = false;
    bool secondaryApplication = false;
    ByteVector pcdCapabilities;
    ByteVector transactionIdentifier;
    std::uint16_t commandCounter = 0;
};

/**
 * \brief What an authentication gives to the secure messaging. See DESFireKeyAuthentication.
 */
struct DESFireAuthenticationResult
{
    ByteVector sessionKey;
    ByteVector macSessionKey;
    ByteVector transactionIdentifier;
    std::uint16_t commandCounter = 0;
};

/**
 * Optional capability implemented alongside KeyStorage for DESFire authentication.
 *
 * Implementations own the authentication protocol and return the session material
 * needed by the current host-side secure messaging implementation. The exchange
 * callback sends an unprotected card command and propagates transport errors;
 * it is valid only for the duration of this call. Implementations must validate
 * card responses and status words.
 * The supplied key is an independent copy; diversification has not been applied.
 * For native ISO and ISO7816 authentication, options.algorithm identifies the
 * requested card algorithm; for ISO7816, options.isPiccMasterKey identifies the PICC
 * master key and isoCommands provides the card's ISO commands.
 * Successful EV2 First results contain two 16-byte session keys and a 4-byte
 * transaction identifier. DUOX First returns session keys matching the AES key
 * length and a 4-byte transaction identifier. DUOX NonFirst returns session keys
 * only; options carries the existing transaction identifier and command counter.
 * Legacy and EV1 modes return the session key for the key type.
 * Failures must throw rather than returning a partial session.
 */
class LLA_CARDS_DESFIRE_API DESFireKeyAuthentication
{
  public:
    using Exchange = std::function<ISO7816Response(std::uint8_t, const ByteVector &)>;

    DESFireKeyAuthentication();
    virtual ~DESFireKeyAuthentication();

    /**
     * \brief Whether authenticate() can be called with this mode.
     */
    virtual bool supportsAuthentication(DESFireAuthenticationMode mode) const = 0;

    /**
     * \brief Authenticate to the card. The description of the class gives the details of each mode.
     * \param mode The authentication command.
     * \param keyno The key number on the card.
     * \param key The key.
     * \param diversification The diversification input, empty if the key is not diversified.
     * \param exchange Sends a command to the card.
     * \param isoCommands The ISO commands of the card, for the ISO7816 mode.
     * \param options The details of the authentication.
     * \throw LibLogicalAccessException if the authentication fails.
     */
    virtual DESFireAuthenticationResult authenticate(
        DESFireAuthenticationMode mode, std::uint8_t keyno,
        std::shared_ptr<DESFireKey> key, const ByteVector &diversification,
        const Exchange &exchange, std::shared_ptr<ISO7816Commands> isoCommands,
        const DESFireAuthenticationOptions &options) = 0;
};

}

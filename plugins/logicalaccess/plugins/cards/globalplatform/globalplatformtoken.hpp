/**
 * \file globalplatformtoken.hpp
 * \brief Tokens that authorize the delegated management of GlobalPlatform cards.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMTOKEN_HPP
#define LOGICALACCESS_GLOBALPLATFORMTOKEN_HPP

#include <logicalaccess/key.hpp>
#include <logicalaccess/plugins/cards/globalplatform/capfile.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformtypes.hpp>

namespace logicalaccess
{
/**
 * \brief Create the tokens of the issuer of the cards. No card is needed.
 *
 * A token is the signature of one operation. Who sends the operation to the card must
 * use exactly the same parameters, with the token as GlobalPlatformToken::value.
 *
 * It has no expiry date, and is valid for all the cards that have the key and that
 * accept its other fields. Only sign a package that you trust.
 */
class LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformTokenSigner
{
  public:
    /**
     * \param key A P256Key, or a GlobalPlatformKey for AES. Its storage does the
     * signatures. If this storage needs a context, the key must be bound first: see
     * bindKeyStorage().
     */
    explicit GlobalPlatformTokenSigner(std::shared_ptr<Key> key);

    /**
     * \brief Authorize GlobalPlatformCommands::loadPackage().
     */
    ByteVector signLoad(const CapFile &package, const GlobalPlatformLoadOptions &options =
                                                    GlobalPlatformLoadOptions()) const;

    /**
     * \brief Authorize GlobalPlatformCommands::installApplet().
     */
    ByteVector signInstallation(const ByteVector &package, const ByteVector &applet,
                                const GlobalPlatformInstallOptions &options =
                                    GlobalPlatformInstallOptions()) const;

    /**
     * \brief Authorize GlobalPlatformCommands::remove().
     */
    ByteVector
    signRemoval(const ByteVector &aid, bool withApplets = false,
                const GlobalPlatformToken &token = GlobalPlatformToken()) const;

    /**
     * \brief Authorize GlobalPlatformCommands::changeSecurityDomain().
     */
    ByteVector
    signChangeOfDomain(const ByteVector &aid, const ByteVector &securityDomain,
                       const GlobalPlatformToken &token = GlobalPlatformToken()) const;

  private:
    ByteVector sign(const ByteVector &command) const;

    std::shared_ptr<Key> key_;
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMTOKEN_HPP */

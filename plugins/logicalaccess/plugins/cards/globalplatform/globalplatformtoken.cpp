/**
 * \file globalplatformtoken.cpp
 * \brief Tokens that authorize the delegated management of GlobalPlatform cards.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformtoken.hpp>

#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformkey.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformoperations.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/services/ecdsa_crypto_service.hpp>

namespace logicalaccess
{
using namespace globalplatform;

GlobalPlatformTokenSigner::GlobalPlatformTokenSigner(std::shared_ptr<Key> key)
    : key_(key)
{
    const auto symmetricKey = std::dynamic_pointer_cast<GlobalPlatformKey>(key);
    EXCEPTION_ASSERT_WITH_LOG(std::dynamic_pointer_cast<P256Key>(key) ||
                                  (symmetricKey && symmetricKey->isAES()),
                              LibLogicalAccessException,
                              "The tokens need a P-256 key or an AES key.");
    EXCEPTION_ASSERT_WITH_LOG(!key->getKeyDiversification(), LibLogicalAccessException,
                              "The key of the tokens can't be diversified.");
}

ByteVector
GlobalPlatformTokenSigner::signLoad(const CapFile &package,
                                    const GlobalPlatformLoadOptions &options) const
{
    return sign(getLoadCommand(package, options, true));
}

ByteVector GlobalPlatformTokenSigner::signInstallation(
    const ByteVector &package, const ByteVector &applet,
    const GlobalPlatformInstallOptions &options) const
{
    return sign(getInstallCommand(package, applet, options, true));
}

ByteVector GlobalPlatformTokenSigner::signRemoval(const ByteVector &aid, bool withApplets,
                                                  const GlobalPlatformToken &token) const
{
    return sign(getRemoveCommand(aid, withApplets, token, true));
}

ByteVector
GlobalPlatformTokenSigner::signChangeOfDomain(const ByteVector &aid,
                                              const ByteVector &securityDomain,
                                              const GlobalPlatformToken &token) const
{
    return sign(getChangeDomainCommand(aid, securityDomain, token, true));
}

ByteVector GlobalPlatformTokenSigner::sign(const ByteVector &command) const
{
    const auto data = getTokenData(command);
    if (const auto key = std::dynamic_pointer_cast<P256Key>(key_))
        return ECDSACryptoService().sign(data, key);
    return AESCryptoService().aes_cmac(data, key_);
}
}

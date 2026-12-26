/**
 * \file globalplatformoperations.hpp
 * \brief The operations that need a token with delegated management.
 *
 * The same functions are used to sign an operation and to send it to a card, so that both
 * are always the same.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMOPERATIONS_HPP
#define LOGICALACCESS_GLOBALPLATFORMOPERATIONS_HPP

#include <logicalaccess/plugins/cards/globalplatform/capfile.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformreceipt.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformtypes.hpp>

namespace logicalaccess
{
namespace globalplatform
{
/**
 * All these commands are CLA, INS, P1, P2, and the data without their length and without
 * the token: see appendToken().
 * \param hasToken Whether there will be a token. The value in the options is not used.
 */
LLA_CARDS_GLOBALPLATFORM_API ByteVector getLoadCommand(
    const CapFile &package, const GlobalPlatformLoadOptions &options, bool hasToken);

LLA_CARDS_GLOBALPLATFORM_API ByteVector
getInstallCommand(const ByteVector &package, const ByteVector &applet,
                  const GlobalPlatformInstallOptions &options, bool hasToken);

LLA_CARDS_GLOBALPLATFORM_API ByteVector getRemoveCommand(const ByteVector &aid,
                                                         bool withApplets,
                                                         const GlobalPlatformToken &token,
                                                         bool hasToken);

LLA_CARDS_GLOBALPLATFORM_API ByteVector
getChangeDomainCommand(const ByteVector &aid, const ByteVector &securityDomain,
                       const GlobalPlatformToken &token, bool hasToken);

/**
 * \brief Get the data that a token signs.
 */
LLA_CARDS_GLOBALPLATFORM_API ByteVector getTokenData(const ByteVector &command);

/**
 * \brief Complete a command with its token, or with nothing if it is empty.
 */
LLA_CARDS_GLOBALPLATFORM_API void appendToken(ByteVector &command,
                                              const ByteVector &token);

/**
 * \brief Read the answer to one of these commands.
 *
 * The operation is done, so this doesn't throw: a malformed receipt is logged, and is
 * the same as no receipt.
 * \param aids What the operation was about, in the order of the specification.
 */
LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformReceipt
readReceipt(const ByteVector &answer, const std::vector<ByteVector> &aids);
}
}

#endif /* LOGICALACCESS_GLOBALPLATFORMOPERATIONS_HPP */

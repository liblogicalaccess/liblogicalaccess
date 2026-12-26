/**
 * \file alirocertificate.hpp
 * \brief Certificates of Aliro.
 */

#ifndef LOGICALACCESS_ALIROCERTIFICATE_HPP
#define LOGICALACCESS_ALIROCERTIFICATE_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/aliro/lla_cards_aliro_api.hpp>

namespace logicalaccess
{
namespace aliro
{
/**
 * \brief Compress the X.509 certificate of a reader, as it is sent to the phones.
 *
 * Throws if the certificate hasn't exactly the fields that Aliro allows for a reader, as a
 * phone couldn't rebuild it, or if it isn't signed by the issuer.
 */
LLA_CARDS_ALIRO_API ByteVector compressCertificate(const ByteVector &certificate,
                                                   const ByteVector &issuerPublicKey);

/**
 * \brief Rebuild the X.509 certificate. Its signature isn't verified.
 */
LLA_CARDS_ALIRO_API ByteVector decompressCertificate(const ByteVector &compressed,
                                                     const ByteVector &issuerPublicKey);

/**
 * \brief Verify the signature (ECDSA with SHA-256) of an X.509 certificate.
 */
LLA_CARDS_ALIRO_API bool verifyCertificate(const ByteVector &certificate,
                                           const ByteVector &issuerPublicKey);

/**
 * \brief Get the public key of an X.509 certificate. Throws if it isn't on P-256.
 */
LLA_CARDS_ALIRO_API ByteVector getCertificatePublicKey(const ByteVector &certificate);
}
}

#endif /* LOGICALACCESS_ALIROCERTIFICATE_HPP */

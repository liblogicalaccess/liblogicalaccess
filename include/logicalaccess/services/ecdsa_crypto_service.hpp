#pragma once

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

#include <memory>

namespace logicalaccess
{
class P256Key;

/**
 * Stateless service to sign with a P256Key. The storage of the key does the signature.
 *
 * If this storage needs a context, the key must be bound first: see bindKeyStorage().
 */
class LLA_CORE_API ECDSACryptoService
{
  public:
    /**
     * \brief Get the public key: the one that was set on the key, or the one that its
     * storage has. It is checked to be on the curve.
     * \return 65 bytes: 04, x and y.
     */
    ByteVector getPublicKey(const std::shared_ptr<P256Key> &key);

    /**
     * \brief Sign data with ECDSA and SHA-256.
     *
     * The signature is checked before it is returned: this finds a storage that has
     * another key than the expected one.
     * \return 64 bytes: r and s.
     */
    ByteVector sign(const ByteVector &data, const std::shared_ptr<P256Key> &key);
};
}

#pragma once

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
/**
 * Connection to a PKCS#11 token, implemented by the PKCS plugin. It is created with
 * LibraryManager::getPKCSConnection(), and closed when it is destroyed.
 *
 * It can be used by several threads.
 */
class LLA_CORE_API PKCSConnection
{
  public:
    virtual ~PKCSConnection() = default;

    /**
     * Log in to the token. Otherwise, this is done by the first operation.
     *
     * If the token rejects the password, the same error is reported from then on without
     * trying again, as tokens get locked after a few attempts.
     */
    virtual void open() = 0;

    virtual bool isOpen() const = 0;

    /**
     * AES-CBC operations with a key of the token, without padding.
     * @param keyId The CKA_ID attribute of the key.
     */
    virtual ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                  const ByteVector &keyId) = 0;
    virtual ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                  const ByteVector &keyId) = 0;
};
}

/**
 * \file tpmconnection.hpp
 * \brief Connection to a TPM. Internal to the library.
 */

#ifndef LOGICALACCESS_TPMCONNECTION_HPP
#define LOGICALACCESS_TPMCONNECTION_HPP

#include <logicalaccess/lla_fwd.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace logicalaccess
{
/**
 * Keeps the TPM connection, and the keys found with it, between operations.
 *
 * Any error closes the connection. The next operation opens it again and looks for its key
 * again. It can be used by several threads, which wait for each other.
 */
class TPMConnection
{
  public:
    struct KeyReference
    {
        uint32_t handle;       // 0 to search by name.
        ByteVector objectName; // Empty to not check it.
    };

    TPMConnection();
    ~TPMConnection();
    TPMConnection(const TPMConnection &) = delete;
    TPMConnection &operator=(const TPMConnection &) = delete;

    void open();
    void close();
    bool isOpen() const;

    /**
     * AES-CBC operation, without padding.
     *
     * If the TPM rejects the authorization of a key, the same one is not tried again until
     * close() is called, as a TPM locks itself after a few attempts.
     */
    ByteVector aesCrypt(const KeyReference &key, const ByteVector &authorization,
                        size_t keyLength, const ByteVector &data, const ByteVector &iv,
                        bool encrypt);

    /**
     * P-256 signature of a SHA-256 digest: r and s. See aesCrypt() for the authorization.
     */
    ByteVector ecdsaSign(const KeyReference &key, const ByteVector &authorization,
                         const ByteVector &digest);

    /**
     * Get the public key of a P-256 key: 04, x and y. No authorization is needed.
     */
    ByteVector getECPublicKey(const KeyReference &key);

  private:
    struct Session;
    using KeyId = std::pair<uint32_t, ByteVector>;

    /**
     * Find the key and run an operation with it, again if the connection was lost.
     * \param authorization Null if the operation doesn't need it.
     * \param isNeeded False to only check the parameters.
     */
    template <typename Operation>
    ByteVector run(const KeyReference &key, const ByteVector *authorization,
                   const Operation &operation, bool isNeeded = true);

    void forgetRejectedAuthorizations();

    mutable std::mutex mutex_;
    std::unique_ptr<Session> session_;
    std::map<KeyId, ByteVector> rejectedAuthorizations_;
};
}

#endif /* LOGICALACCESS_TPMCONNECTION_HPP */

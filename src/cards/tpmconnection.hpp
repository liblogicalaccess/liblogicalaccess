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

  private:
    struct Session;
    using KeyId = std::pair<uint32_t, ByteVector>;

    void forgetRejectedAuthorizations();

    mutable std::mutex mutex_;
    std::unique_ptr<Session> session_;
    std::map<KeyId, ByteVector> rejectedAuthorizations_;
};
}

#endif /* LOGICALACCESS_TPMCONNECTION_HPP */

#pragma once

#include "pkcs11client.hpp"

#include <logicalaccess/lla_fwd.hpp>

#include <atomic>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * Logged-in sessions with a token, kept open between operations.
 *
 * PKCS#11 allows a single operation at a time per session, so concurrent operations each
 * use their own. PKCS#11 also shares the login state between all sessions of the process
 * with a token, so there is a single pool per token while it is in use.
 *
 * Destroying the pool closes its sessions. The token then ends the login if it follows the
 * PKCS#11 specification.
 */
class SessionPool
{
  public:
    /**
     * Get the pool of a token. It is shared with the callers that already have it.
     */
    static std::shared_ptr<SessionPool> get(std::shared_ptr<pkcs11::Library> library,
                                            CK_SLOT_ID slot, const std::string &password);

    SessionPool(std::shared_ptr<pkcs11::Library> library, CK_SLOT_ID slot,
                const std::string &password);

    /**
     * Also wipes the password from the memory.
     */
    ~SessionPool();

    SessionPool(const SessionPool &)            = delete;
    SessionPool &operator=(const SessionPool &) = delete;

    /**
     * Make sure that we are logged in.
     */
    void open();

    bool isOpen() const;

    using Operation = std::function<ByteVector(pkcs11::Session &, CK_OBJECT_HANDLE)>;
    using KeyFinder = CK_OBJECT_HANDLE (pkcs11::Session::*)(const ByteVector &);

    /**
     * Run an operation with a session and the key that has the given CKA_ID.
     *
     * The operation runs a second time, with a new session, if the first one failed
     * because the session, the login or the key handle was lost.
     * @param find How to find the key.
     */
    ByteVector run(const ByteVector &keyId, const Operation &operation,
                   KeyFinder find = &pkcs11::Session::findKey);

    /**
     * Create a key with a function, unless an object already has the given CKA_ID.
     */
    void createKey(const ByteVector &keyId, const std::function<void(pkcs11::Session &)> &create);

    void deleteKey(const ByteVector &keyId);

    std::vector<PKCSAttributes> findObjects(const PKCSAttributes &attributes,
                                            const std::vector<unsigned long> &types);

    /**
     * End the login of the whole process with the token.
     */
    void logout();

  private:
    struct PooledSession
    {
        PooledSession(std::unique_ptr<pkcs11::Session> s, unsigned g)
            : session(std::move(s))
            , generation(g)
        {
        }

        const std::unique_ptr<pkcs11::Session> session;
        const unsigned generation;
        std::map<ByteVector, CK_OBJECT_HANDLE> keys;
        std::map<ByteVector, CK_OBJECT_HANDLE> privateKeys;
    };

    /**
     * Take an idle session, or null if there is none.
     */
    std::unique_ptr<PooledSession> takeIdle();
    std::unique_ptr<PooledSession> connect(bool readWrite = false);
    void release(std::unique_ptr<PooledSession> session);

    /**
     * Close the idle sessions now, and the others once they are released.
     */
    void discardSessions();

    /**
     * Get the handle of a key, or CK_INVALID_HANDLE if the session does not see it.
     */
    static CK_OBJECT_HANDLE findKey(PooledSession &session, const ByteVector &keyId,
                                    KeyFinder find);

    const std::shared_ptr<pkcs11::Library> library_;
    const CK_SLOT_ID slot_;
    std::string password_;

    std::mutex loginMutex_;
    std::exception_ptr passwordError_;
    std::atomic<bool> loggedIn_{false};

    /// To check that an identity is free, then use it.
    std::mutex keyManagementMutex_;

    std::atomic<unsigned> generation_{0};
    std::mutex idleMutex_;
    std::vector<std::unique_ptr<PooledSession>> idle_;
};
}

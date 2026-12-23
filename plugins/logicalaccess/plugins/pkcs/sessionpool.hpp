#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include "cppkcs11/cppkcs11.hpp"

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
    static std::shared_ptr<SessionPool> get(std::shared_ptr<cppkcs::Library> library,
                                            CK_SLOT_ID slot, const std::string &password);

    SessionPool(std::shared_ptr<cppkcs::Library> library, CK_SLOT_ID slot,
                const std::string &password);

    /**
     * Make sure that we are logged in.
     */
    void open();

    bool isOpen() const;

    using Operation = std::function<ByteVector(cppkcs::Session &, const cppkcs::Object &)>;

    /**
     * Run an operation with a session and the key that has the given CKA_ID.
     *
     * The operation runs a second time, with a new session, if the first one failed
     * because the session, the login or the key handle was lost.
     */
    ByteVector run(const ByteVector &keyId, const Operation &operation);

  private:
    struct PooledSession
    {
        explicit PooledSession(cppkcs::Session &&s)
            : session(std::move(s))
        {
        }

        cppkcs::Session session;
        std::map<ByteVector, CK_OBJECT_HANDLE> keys;
    };

    /**
     * Take an idle session, or null if there is none.
     */
    std::unique_ptr<PooledSession> takeIdle();
    std::unique_ptr<PooledSession> connect();
    void release(std::unique_ptr<PooledSession> session);
    void closeIdle();

    /**
     * Get the handle of a key, or 0 if the session does not see it.
     */
    static CK_OBJECT_HANDLE findKey(PooledSession &session, const ByteVector &keyId);

    const std::shared_ptr<cppkcs::Library> library_;
    const CK_SLOT_ID slot_;
    const std::string password_;

    std::mutex loginMutex_;
    std::exception_ptr passwordError_;
    std::atomic<bool> loggedIn_{false};

    std::mutex idleMutex_;
    std::vector<std::unique_ptr<PooledSession>> idle_;
};
}

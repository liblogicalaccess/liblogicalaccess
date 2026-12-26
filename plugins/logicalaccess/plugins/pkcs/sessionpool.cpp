#include "sessionpool.hpp"

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/crypto.h>

#include <utility>

namespace logicalaccess
{
namespace
{
constexpr size_t MAX_IDLE_SESSIONS = 4;

bool isPasswordError(CK_RV error)
{
    switch (error)
    {
    case CKR_PIN_INCORRECT:
    case CKR_PIN_INVALID:
    case CKR_PIN_LEN_RANGE:
    case CKR_PIN_EXPIRED:
    case CKR_PIN_LOCKED: return true;
    default: return false;
    }
}

/**
 * Whether what we kept from previous operations may be the cause of the error.
 */
bool isConnectionLost(CK_RV error)
{
    switch (error)
    {
    case CKR_SESSION_HANDLE_INVALID:
    case CKR_SESSION_CLOSED:
    case CKR_USER_NOT_LOGGED_IN:
    case CKR_KEY_HANDLE_INVALID:
    case CKR_OBJECT_HANDLE_INVALID:
    case CKR_DEVICE_ERROR:
    case CKR_DEVICE_REMOVED:
    case CKR_TOKEN_NOT_PRESENT: return true;
    default: return false;
    }
}
}

std::shared_ptr<SessionPool> SessionPool::get(std::shared_ptr<pkcs11::Library> library,
                                              CK_SLOT_ID slot, const std::string &password)
{
    // Never destroyed, as contexts with a static lifetime may outlive them.
    static auto &mutex = *new std::mutex;
    static auto &pools =
        *new std::map<std::pair<pkcs11::Library *, CK_SLOT_ID>, std::weak_ptr<SessionPool>>;

    std::lock_guard<std::mutex> lock(mutex);
    auto &entry = pools[std::make_pair(library.get(), slot)];
    auto pool   = entry.lock();
    if (pool && pool->password_ == password)
        return pool;

    // Once logged in, the token accepts all our sessions whatever their password is: do not
    // let a wrong one go unnoticed.
    EXCEPTION_ASSERT_WITH_LOG(!pool || !pool->isOpen(), LibLogicalAccessException,
                              "The PKCS#11 token is already in use with another password.");
    pool  = std::make_shared<SessionPool>(std::move(library), slot, password);
    entry = pool;
    return pool;
}

SessionPool::SessionPool(std::shared_ptr<pkcs11::Library> library, CK_SLOT_ID slot,
                         const std::string &password)
    : library_(std::move(library))
    , slot_(slot)
    , password_(password)
{
}

SessionPool::~SessionPool()
{
    if (!password_.empty())
        OPENSSL_cleanse(&password_[0], password_.size());
}

void SessionPool::open()
{
    auto session = takeIdle();
    release(session ? std::move(session) : connect());
}

bool SessionPool::isOpen() const
{
    return loggedIn_;
}

ByteVector SessionPool::run(const ByteVector &keyId, const Operation &operation,
                            KeyFinder find)
{
    for (bool canRetry = true;; canRetry = false)
    {
        try
        {
            auto session      = takeIdle();
            const bool reused = session != nullptr;
            if (!session)
                session = connect();

            const auto handle = findKey(*session, keyId, find);
            if (handle == CK_INVALID_HANDLE)
            {
                // Tokens hide their keys, instead of reporting an error, if the login is lost.
                if (reused && canRetry)
                {
                    session.reset();
                    discardSessions();
                    continue;
                }
                release(std::move(session));
                THROW_EXCEPTION_WITH_LOG(
                    LibLogicalAccessException,
                    "No PKCS#11 object matches the configured key identity.");
            }

            auto result = operation(*session->session, handle);
            release(std::move(session));
            return result;
        }
        catch (const pkcs11::Error &e)
        {
            // The session is not released: an operation may still be active on it.
            if (!canRetry || !isConnectionLost(e.code()))
                throw;
            LOG(LogLevel::WARNINGS) << "PKCS#11 session lost, connecting again: " << e.what();
            discardSessions();
        }
    }
}

void SessionPool::createKey(const ByteVector &keyId,
                            const std::function<void(pkcs11::Session &)> &create)
{
    EXCEPTION_ASSERT_WITH_LOG(!keyId.empty(), LibLogicalAccessException,
                              "A PKCS#11 key needs an identity.");
    std::lock_guard<std::mutex> lock(keyManagementMutex_);
    const auto session = connect(true);
    EXCEPTION_ASSERT_WITH_LOG(session->session->findKey(keyId) == CK_INVALID_HANDLE,
                              LibLogicalAccessException,
                              "A PKCS#11 object already has this identity.");
    create(*session->session);
}

void SessionPool::deleteKey(const ByteVector &keyId)
{
    EXCEPTION_ASSERT_WITH_LOG(!keyId.empty(), LibLogicalAccessException,
                              "A PKCS#11 key needs an identity.");
    std::lock_guard<std::mutex> lock(keyManagementMutex_);
    connect(true)->session->deleteKey(keyId);
    // The token may give the handle that they remember to another key.
    discardSessions();
}

std::vector<PKCSAttributes> SessionPool::findObjects(const PKCSAttributes &attributes,
                                                     const std::vector<unsigned long> &types)
{
    // With a new session, because tokens hide objects if the login of an old one is lost.
    const auto session = connect();
    std::vector<PKCSAttributes> result;
    for (const auto object : session->session->findObjects(attributes))
        result.push_back(session->session->getAttributes(object, types));
    return result;
}

void SessionPool::logout()
{
    std::lock_guard<std::mutex> lock(loginMutex_);
    try
    {
        library_->openSession(slot_, false)->logout();
    }
    catch (const pkcs11::Error &e)
    {
        if (e.code() != CKR_USER_NOT_LOGGED_IN)
            throw;
    }
    loggedIn_ = false;
    discardSessions();
}

std::unique_ptr<SessionPool::PooledSession> SessionPool::takeIdle()
{
    std::lock_guard<std::mutex> lock(idleMutex_);
    if (idle_.empty())
        return nullptr;
    auto session = std::move(idle_.back());
    idle_.pop_back();
    return session;
}

std::unique_ptr<SessionPool::PooledSession> SessionPool::connect(bool readWrite)
{
    // One at a time, so that a wrong password is only tried once.
    std::lock_guard<std::mutex> lock(loginMutex_);
    if (passwordError_)
        std::rethrow_exception(passwordError_);

    auto session = std::make_unique<PooledSession>(library_->openSession(slot_, readWrite),
                                                   generation_.load());
    try
    {
        session->session->login(password_);
    }
    catch (const pkcs11::Error &e)
    {
        // Expected if we have other sessions, if the application uses the token too, or if
        // the token keeps the login after its last session is closed.
        if (e.code() != CKR_USER_ALREADY_LOGGED_IN)
        {
            if (isPasswordError(e.code()))
            {
                passwordError_ = std::current_exception();
                loggedIn_      = false;
            }
            throw;
        }
    }
    loggedIn_ = true;
    return session;
}

void SessionPool::release(std::unique_ptr<PooledSession> session)
{
    std::lock_guard<std::mutex> lock(idleMutex_);
    if (session->generation == generation_ && idle_.size() < MAX_IDLE_SESSIONS)
        idle_.push_back(std::move(session));
}

void SessionPool::discardSessions()
{
    // Declared before the lock, to close the sessions once it is released.
    std::vector<std::unique_ptr<PooledSession>> sessions;
    std::lock_guard<std::mutex> lock(idleMutex_);
    ++generation_;
    sessions.swap(idle_);
}

CK_OBJECT_HANDLE SessionPool::findKey(PooledSession &session, const ByteVector &keyId,
                                      KeyFinder find)
{
    // A key can have the same identity as a private key.
    auto &keys = find == &pkcs11::Session::findPrivateKey ? session.privateKeys : session.keys;
    const auto known = keys.find(keyId);
    if (known != keys.end())
        return known->second;

    const auto handle = (session.session.get()->*find)(keyId);
    if (handle != CK_INVALID_HANDLE)
        keys[keyId] = handle;
    return handle;
}
}

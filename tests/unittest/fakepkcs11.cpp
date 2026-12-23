/**
 * Minimal PKCS#11 library used by test_pkcskeystorage. It only implements what the PKCS plugin
 * calls. The slot selects how the token handles the login state:
 *   - slot 0: the login ends with the last session, as the PKCS#11 specification requires.
 *   - slot 1: the login outlives the sessions, as Google's Cloud KMS library does.
 *
 * Both slots require the "1234" PIN and hold a single key, whose CKA_ID is {0x01, 0x02}.
 * "Encryption" is a XOR with the IV and FAKE_PKCS11_MASK, which is enough to check what
 * reaches the token. The library is built twice, with different masks.
 */

#include "fakepkcs11.hpp"

#include "cppkcs11/native_pkcs.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace
{
constexpr CK_SLOT_ID SLOT_COUNT        = 2;
constexpr CK_SLOT_ID STICKY_LOGIN_SLOT = 1;

struct FakeSession
{
    CK_SLOT_ID slot = 0;
    bool found      = false;
    std::vector<CK_BYTE> iv;
};

std::mutex mutex;
std::map<CK_SESSION_HANDLE, FakeSession> sessions;
CK_SESSION_HANDLE nextSession = 1;
bool loggedIn[SLOT_COUNT]     = {};
CK_OBJECT_HANDLE keyHandle    = 42;
bool initialized              = false;
FakePKCS11Counters counters;

CK_RV cryptInit(CK_SESSION_HANDLE handle, CK_MECHANISM_PTR mechanism, CK_OBJECT_HANDLE key)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (!loggedIn[session->second.slot])
        return CKR_USER_NOT_LOGGED_IN;
    if (key != keyHandle)
        return CKR_KEY_HANDLE_INVALID;
    if (mechanism->mechanism != CKM_AES_CBC || mechanism->ulParameterLen != 16)
        return CKR_MECHANISM_INVALID;
    const auto iv = static_cast<const CK_BYTE *>(mechanism->pParameter);
    session->second.iv.assign(iv, iv + 16);
    return CKR_OK;
}

CK_RV crypt(CK_SESSION_HANDLE handle, const CK_BYTE *input, CK_ULONG length, CK_BYTE *output,
            CK_ULONG *outputLength)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (session->second.iv.empty())
        return CKR_OPERATION_NOT_INITIALIZED;
    if (*outputLength < length)
        return CKR_BUFFER_TOO_SMALL;
    for (CK_ULONG i = 0; i < length; ++i)
        output[i] = static_cast<CK_BYTE>(input[i] ^ session->second.iv[i % 16] ^ FAKE_PKCS11_MASK);
    *outputLength = length;
    session->second.iv.clear();
    return CKR_OK;
}
}

FakePKCS11Counters fakePKCS11Counters()
{
    std::lock_guard<std::mutex> lock(mutex);
    auto result         = counters;
    result.openSessions = static_cast<int>(sessions.size());
    return result;
}

void fakePKCS11ResetCounters()
{
    std::lock_guard<std::mutex> lock(mutex);
    counters = FakePKCS11Counters();
}

void fakePKCS11LoseSessions()
{
    std::lock_guard<std::mutex> lock(mutex);
    sessions.clear();
    std::fill(std::begin(loggedIn), std::end(loggedIn), false);
}

void fakePKCS11LoseLogin()
{
    std::lock_guard<std::mutex> lock(mutex);
    std::fill(std::begin(loggedIn), std::end(loggedIn), false);
}

void fakePKCS11ChangeKeyHandle()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++keyHandle;
}

extern "C" {

CK_RV C_Initialize(CK_VOID_PTR args)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (args == nullptr ||
        !(static_cast<CK_C_INITIALIZE_ARGS_PTR>(args)->flags & CKF_OS_LOCKING_OK))
        return CKR_CANT_LOCK;
    if (initialized)
        return CKR_CRYPTOKI_ALREADY_INITIALIZED;
    initialized = true;
    return CKR_OK;
}

CK_RV C_Finalize(CK_VOID_PTR)
{
    return CKR_OK;
}

CK_RV C_OpenSession(CK_SLOT_ID slot, CK_FLAGS, CK_VOID_PTR, CK_NOTIFY,
                    CK_SESSION_HANDLE_PTR handle)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (slot >= SLOT_COUNT)
        return CKR_SLOT_ID_INVALID;
    ++counters.sessionsOpened;
    *handle                = nextSession++;
    sessions[*handle].slot = slot;
    return CKR_OK;
}

CK_RV C_CloseSession(CK_SESSION_HANDLE handle)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    const CK_SLOT_ID slot = session->second.slot;
    sessions.erase(session);
    const bool lastSession =
        std::none_of(sessions.begin(), sessions.end(),
                     [slot](const std::pair<const CK_SESSION_HANDLE, FakeSession> &other) {
                         return other.second.slot == slot;
                     });
    if (lastSession && slot != STICKY_LOGIN_SLOT)
        loggedIn[slot] = false;
    return CKR_OK;
}

CK_RV C_Login(CK_SESSION_HANDLE handle, CK_USER_TYPE, CK_UTF8CHAR_PTR pin, CK_ULONG pinLength)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (loggedIn[session->second.slot])
        return CKR_USER_ALREADY_LOGGED_IN;
    ++counters.loginAttempts;
    if (std::string(pin, pin + pinLength) != "1234")
        return CKR_PIN_INCORRECT;
    loggedIn[session->second.slot] = true;
    return CKR_OK;
}

CK_RV C_Logout(CK_SESSION_HANDLE handle)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    loggedIn[session->second.slot] = false;
    return CKR_OK;
}

CK_RV C_FindObjectsInit(CK_SESSION_HANDLE handle, CK_ATTRIBUTE_PTR attributes, CK_ULONG count)
{
    static const CK_BYTE id[] = {0x01, 0x02};

    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    ++counters.keySearches;
    session->second.found = loggedIn[session->second.slot] && count == 1 &&
                            attributes[0].type == CKA_ID &&
                            attributes[0].ulValueLen == sizeof(id) &&
                            std::memcmp(attributes[0].pValue, id, sizeof(id)) == 0;
    return CKR_OK;
}

CK_RV C_FindObjects(CK_SESSION_HANDLE handle, CK_OBJECT_HANDLE_PTR objects, CK_ULONG,
                    CK_ULONG_PTR count)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    *count = session->second.found ? 1 : 0;
    if (session->second.found)
        objects[0] = keyHandle;
    session->second.found = false;
    return CKR_OK;
}

CK_RV C_FindObjectsFinal(CK_SESSION_HANDLE)
{
    return CKR_OK;
}

CK_RV C_EncryptInit(CK_SESSION_HANDLE handle, CK_MECHANISM_PTR mechanism, CK_OBJECT_HANDLE key)
{
    return cryptInit(handle, mechanism, key);
}

CK_RV C_Encrypt(CK_SESSION_HANDLE handle, CK_BYTE_PTR data, CK_ULONG length, CK_BYTE_PTR output,
                CK_ULONG_PTR outputLength)
{
    return crypt(handle, data, length, output, outputLength);
}

CK_RV C_DecryptInit(CK_SESSION_HANDLE handle, CK_MECHANISM_PTR mechanism, CK_OBJECT_HANDLE key)
{
    return cryptInit(handle, mechanism, key);
}

CK_RV C_Decrypt(CK_SESSION_HANDLE handle, CK_BYTE_PTR data, CK_ULONG length, CK_BYTE_PTR output,
                CK_ULONG_PTR outputLength)
{
    return crypt(handle, data, length, output, outputLength);
}

// Never called by the PKCS plugin, but cppkcs11 requires these symbols to load the library.

CK_RV C_GetSlotList(CK_BBOOL, CK_SLOT_ID_PTR, CK_ULONG_PTR)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_GetSlotInfo(CK_SLOT_ID, CK_SLOT_INFO_PTR)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_GetTokenInfo(CK_SLOT_ID, CK_TOKEN_INFO_PTR)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_GetAttributeValue(CK_SESSION_HANDLE, CK_OBJECT_HANDLE, CK_ATTRIBUTE_PTR, CK_ULONG)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_CreateObject(CK_SESSION_HANDLE, CK_ATTRIBUTE_PTR, CK_ULONG, CK_OBJECT_HANDLE_PTR)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_DestroyObject(CK_SESSION_HANDLE, CK_OBJECT_HANDLE)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_GenerateKey(CK_SESSION_HANDLE, CK_MECHANISM_PTR, CK_ATTRIBUTE_PTR, CK_ULONG,
                    CK_OBJECT_HANDLE_PTR)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}

CK_RV C_DeriveKey(CK_SESSION_HANDLE, CK_MECHANISM_PTR, CK_OBJECT_HANDLE, CK_ATTRIBUTE_PTR,
                  CK_ULONG, CK_OBJECT_HANDLE_PTR)
{
    return CKR_FUNCTION_NOT_SUPPORTED;
}
}

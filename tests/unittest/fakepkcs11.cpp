/**
 * Minimal PKCS#11 library used by test_pkcskeystorage. It only implements what the PKCS plugin
 * calls. The slot selects how the token handles the login state:
 *   - slot 0: the login ends with the last session, as the PKCS#11 specification requires.
 *   - slot 1: the login outlives the sessions, as Google's Cloud KMS library does.
 *
 * Both slots require the "1234" PIN and hold a key, whose CKA_ID is {0x01, 0x02}. Other ones can
 * be created.
 * "Encryption" is a XOR with the IV and FAKE_PKCS11_MASK, which is enough to check what
 * reaches the token. The library is built twice, with different masks.
 */

#include "fakepkcs11.hpp"

#include "pkcs11.h"

#include <logicalaccess/plugins/crypto/p256.hpp>

#include <algorithm>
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
    bool readWrite  = false;
    std::vector<CK_OBJECT_HANDLE> found;
    std::vector<CK_BYTE> iv;
    CK_OBJECT_HANDLE signingKey = CK_INVALID_HANDLE;
};

std::mutex mutex;
std::map<CK_SESSION_HANDLE, FakeSession> sessions;
CK_SESSION_HANDLE nextSession = 1;
bool loggedIn[SLOT_COUNT]     = {};
CK_OBJECT_HANDLE keyHandle    = 42;
using Attributes              = std::map<CK_ATTRIBUTE_TYPE, std::vector<CK_BYTE>>;
std::map<CK_OBJECT_HANDLE, Attributes> createdObjects;
CK_OBJECT_HANDLE nextObject = 1000;
std::map<CK_OBJECT_HANDLE, Attributes> p256Keys;
bool initialized              = false;
FakePKCS11Counters counters;

template <typename T>
std::vector<CK_BYTE> raw(T value)
{
    const auto bytes = reinterpret_cast<const CK_BYTE *>(&value);
    return std::vector<CK_BYTE>(bytes, bytes + sizeof(value));
}

std::map<CK_OBJECT_HANDLE, Attributes> allObjects()
{
    auto result = createdObjects;
    result.insert(p256Keys.begin(), p256Keys.end());
    result[keyHandle] = {{CKA_ID, {0x01, 0x02}},
                         {CKA_CLASS, raw<CK_ULONG>(CKO_SECRET_KEY)},
                         {CKA_LABEL, {'f', 'a', 'k', 'e'}}};
    return result;
}

CK_RV createObject(CK_SESSION_HANDLE handle, CK_ATTRIBUTE_PTR attributes, CK_ULONG count,
                   CK_ATTRIBUTE_TYPE requiredAttribute, CK_OBJECT_HANDLE_PTR object)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (!loggedIn[session->second.slot])
        return CKR_USER_NOT_LOGGED_IN;
    if (!session->second.readWrite)
        return CKR_SESSION_READ_ONLY;
    Attributes values;
    for (CK_ULONG i = 0; i < count; ++i)
    {
        const auto value = static_cast<const CK_BYTE *>(attributes[i].pValue);
        values[attributes[i].type].assign(value, value + attributes[i].ulValueLen);
    }
    if (values.count(requiredAttribute) == 0)
        return CKR_TEMPLATE_INCOMPLETE;
    *object                 = nextObject++;
    createdObjects[*object] = values;
    return CKR_OK;
}

template <size_t Size>
void setText(CK_UTF8CHAR (&field)[Size], const std::string &text)
{
    std::fill(std::begin(field), std::end(field), static_cast<CK_UTF8CHAR>(' '));
    std::copy(text.begin(), text.end(), field);
}

CK_RV cryptInit(CK_SESSION_HANDLE handle, CK_MECHANISM_PTR mechanism, CK_OBJECT_HANDLE key)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (!loggedIn[session->second.slot])
        return CKR_USER_NOT_LOGGED_IN;
    if (allObjects().count(key) == 0)
        return CKR_KEY_HANDLE_INVALID;
    const CK_ULONG blockSize = mechanism->mechanism == CKM_DES3_CBC ? 8 : 16;
    if ((mechanism->mechanism != CKM_AES_CBC && mechanism->mechanism != CKM_DES3_CBC) ||
        mechanism->ulParameterLen != blockSize)
        return CKR_MECHANISM_INVALID;
    const auto iv = static_cast<const CK_BYTE *>(mechanism->pParameter);
    session->second.iv.assign(iv, iv + blockSize);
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
    const auto &iv = session->second.iv;
    for (CK_ULONG i = 0; i < length; ++i)
        output[i] = static_cast<CK_BYTE>(input[i] ^ iv[i % iv.size()] ^ FAKE_PKCS11_MASK);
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

void fakePKCS11AddP256Keys(const std::vector<unsigned char> &publicKey,
                           const std::vector<unsigned char> &privateKey)
{
    std::lock_guard<std::mutex> lock(mutex);
    auto encodedKey = publicKey;
    encodedKey.insert(encodedKey.begin(), {0x04, 0x41});
    const Attributes key = {{CKA_CLASS, raw<CK_ULONG>(CKO_PRIVATE_KEY)}, {CKA_VALUE, privateKey}};
    // The public keys are found first.
    p256Keys[2] = {{CKA_CLASS, raw<CK_ULONG>(CKO_PUBLIC_KEY)},
                   {CKA_ID, {0x01, 0x02}},
                   {CKA_EC_POINT, encodedKey}};
    p256Keys[3]               = p256Keys[2];
    p256Keys[3][CKA_ID]       = {0x05};
    p256Keys[4]               = key;
    p256Keys[4][CKA_ID]       = {0x01, 0x02};
    p256Keys[5]               = key;
    p256Keys[5][CKA_ID]       = {0x03};
    p256Keys[5][CKA_EC_POINT] = publicKey;
    p256Keys[6]               = key;
    p256Keys[6][CKA_ID]       = {0x04};
    p256Keys[7]               = key;
    p256Keys[7][CKA_ID]       = {0x05};
    ++p256Keys[7][CKA_VALUE].back();
}

void fakePKCS11RemoveP256Keys()
{
    std::lock_guard<std::mutex> lock(mutex);
    p256Keys.clear();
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

CK_RV C_OpenSession(CK_SLOT_ID slot, CK_FLAGS flags, CK_VOID_PTR, CK_NOTIFY,
                    CK_SESSION_HANDLE_PTR handle)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (slot >= SLOT_COUNT)
        return CKR_SLOT_ID_INVALID;
    ++counters.sessionsOpened;
    *handle                = nextSession++;
    sessions[*handle].slot = slot;
    sessions[*handle].readWrite = (flags & CKF_RW_SESSION) != 0;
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
    if (!loggedIn[session->second.slot])
        return CKR_USER_NOT_LOGGED_IN;
    loggedIn[session->second.slot] = false;
    return CKR_OK;
}

CK_RV C_FindObjectsInit(CK_SESSION_HANDLE handle, CK_ATTRIBUTE_PTR attributes, CK_ULONG count)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    ++counters.keySearches;
    session->second.found.clear();
    if (!loggedIn[session->second.slot])
        return CKR_OK;
    for (const auto &object : allObjects())
    {
        bool matches = true;
        for (CK_ULONG i = 0; i < count; ++i)
        {
            const auto bytes = static_cast<const CK_BYTE *>(attributes[i].pValue);
            const std::vector<CK_BYTE> value(bytes, bytes + attributes[i].ulValueLen);
            const auto actual = object.second.find(attributes[i].type);
            matches = matches && actual != object.second.end() && actual->second == value;
        }
        if (matches)
            session->second.found.push_back(object.first);
    }
    return CKR_OK;
}

CK_RV C_FindObjects(CK_SESSION_HANDLE handle, CK_OBJECT_HANDLE_PTR objects, CK_ULONG max,
                    CK_ULONG_PTR count)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    auto &found = session->second.found;
    *count      = (std::min)(max, static_cast<CK_ULONG>(found.size()));
    std::copy(found.begin(), found.begin() + *count, objects);
    found.erase(found.begin(), found.begin() + *count);
    return CKR_OK;
}

CK_RV C_FindObjectsFinal(CK_SESSION_HANDLE)
{
    return CKR_OK;
}

CK_RV C_GetAttributeValue(CK_SESSION_HANDLE, CK_OBJECT_HANDLE handle, CK_ATTRIBUTE_PTR attribute,
                          CK_ULONG)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto objects = allObjects();
    const auto object  = objects.find(handle);
    if (object == objects.end())
        return CKR_OBJECT_HANDLE_INVALID;
    const auto value = object->second.find(attribute->type);
    if (attribute->type == CKA_VALUE || value == object->second.end())
    {
        attribute->ulValueLen = CK_UNAVAILABLE_INFORMATION;
        return attribute->type == CKA_VALUE ? CKR_ATTRIBUTE_SENSITIVE
                                            : CKR_ATTRIBUTE_TYPE_INVALID;
    }
    if (attribute->pValue != nullptr)
    {
        if (attribute->ulValueLen < value->second.size())
            return CKR_BUFFER_TOO_SMALL;
        std::copy(value->second.begin(), value->second.end(),
                  static_cast<CK_BYTE *>(attribute->pValue));
    }
    attribute->ulValueLen = static_cast<CK_ULONG>(value->second.size());
    return CKR_OK;
}

CK_RV C_GenerateKey(CK_SESSION_HANDLE session, CK_MECHANISM_PTR mechanism,
                    CK_ATTRIBUTE_PTR attributes, CK_ULONG count, CK_OBJECT_HANDLE_PTR key)
{
    if (mechanism->mechanism != CKM_AES_KEY_GEN)
        return CKR_MECHANISM_INVALID;
    return createObject(session, attributes, count, CKA_VALUE_LEN, key);
}

CK_RV C_CreateObject(CK_SESSION_HANDLE session, CK_ATTRIBUTE_PTR attributes, CK_ULONG count,
                     CK_OBJECT_HANDLE_PTR object)
{
    return createObject(session, attributes, count, CKA_VALUE, object);
}

CK_RV C_DestroyObject(CK_SESSION_HANDLE handle, CK_OBJECT_HANDLE object)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (!session->second.readWrite)
        return CKR_SESSION_READ_ONLY;
    return createdObjects.erase(object) != 0 ? CKR_OK : CKR_OBJECT_HANDLE_INVALID;
}

CK_RV C_GetSlotList(CK_BBOOL, CK_SLOT_ID_PTR slots, CK_ULONG_PTR count)
{
    if (slots != nullptr)
    {
        if (*count < SLOT_COUNT + 1)
            return CKR_BUFFER_TOO_SMALL;
        for (CK_SLOT_ID i = 0; i <= SLOT_COUNT; ++i)
            slots[i] = i;
    }
    *count = SLOT_COUNT + 1; // The last one is empty.
    return CKR_OK;
}

CK_RV C_GetSlotInfo(CK_SLOT_ID slot, CK_SLOT_INFO_PTR info)
{
    setText(info->slotDescription, "Fake slot " + std::to_string(slot));
    setText(info->manufacturerID, "LLA");
    info->flags = slot < SLOT_COUNT ? CKF_TOKEN_PRESENT : 0;
    return CKR_OK;
}

CK_RV C_GetTokenInfo(CK_SLOT_ID slot, CK_TOKEN_INFO_PTR info)
{
    if (slot >= SLOT_COUNT)
        return CKR_TOKEN_NOT_PRESENT;
    setText(info->label, std::string(32, 'L')); // No padding.
    setText(info->manufacturerID, "LLA");
    setText(info->model, "Fake token");
    setText(info->serialNumber, "123");
    info->flags = CKF_LOGIN_REQUIRED;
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

CK_RV C_SignInit(CK_SESSION_HANDLE handle, CK_MECHANISM_PTR mechanism, CK_OBJECT_HANDLE key)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (!loggedIn[session->second.slot])
        return CKR_USER_NOT_LOGGED_IN;
    const auto object = p256Keys.find(key);
    if (object == p256Keys.end() || object->second.count(CKA_VALUE) == 0)
        return CKR_KEY_HANDLE_INVALID;
    if (mechanism->mechanism != CKM_ECDSA || mechanism->ulParameterLen != 0)
        return CKR_MECHANISM_INVALID;
    session->second.signingKey = key;
    return CKR_OK;
}

CK_RV C_Sign(CK_SESSION_HANDLE handle, CK_BYTE_PTR data, CK_ULONG length, CK_BYTE_PTR output,
             CK_ULONG_PTR outputLength)
{
    std::lock_guard<std::mutex> lock(mutex);
    const auto session = sessions.find(handle);
    if (session == sessions.end())
        return CKR_SESSION_HANDLE_INVALID;
    if (session->second.signingKey == CK_INVALID_HANDLE)
        return CKR_OPERATION_NOT_INITIALIZED;
    if (length != logicalaccess::p256::DIGEST_SIZE)
        return CKR_DATA_LEN_RANGE;
    const auto signature = logicalaccess::p256::sign(
        p256Keys[session->second.signingKey][CKA_VALUE], {data, data + length});
    session->second.signingKey = CK_INVALID_HANDLE;
    if (*outputLength < signature.size())
        return CKR_BUFFER_TOO_SMALL;
    std::copy(signature.begin(), signature.end(), output);
    *outputLength = static_cast<CK_ULONG>(signature.size());
    return CKR_OK;
}

CK_RV C_GetFunctionList(CK_FUNCTION_LIST_PTR_PTR list)
{
    // The functions that the PKCS plugin doesn't need are null.
    static CK_FUNCTION_LIST functions = [] {
        CK_FUNCTION_LIST result{};
        result.version            = {CRYPTOKI_VERSION_MAJOR, CRYPTOKI_VERSION_MINOR};
        result.C_Initialize       = C_Initialize;
        result.C_Finalize         = C_Finalize;
        result.C_GetFunctionList  = C_GetFunctionList;
        result.C_OpenSession      = C_OpenSession;
        result.C_CloseSession     = C_CloseSession;
        result.C_Login            = C_Login;
        result.C_Logout           = C_Logout;
        result.C_FindObjectsInit  = C_FindObjectsInit;
        result.C_FindObjects      = C_FindObjects;
        result.C_FindObjectsFinal = C_FindObjectsFinal;
        result.C_GetAttributeValue = C_GetAttributeValue;
        result.C_GenerateKey      = C_GenerateKey;
        result.C_CreateObject     = C_CreateObject;
        result.C_DestroyObject    = C_DestroyObject;
        result.C_GetSlotList      = C_GetSlotList;
        result.C_GetSlotInfo      = C_GetSlotInfo;
        result.C_GetTokenInfo     = C_GetTokenInfo;
        result.C_EncryptInit      = C_EncryptInit;
        result.C_Encrypt          = C_Encrypt;
        result.C_DecryptInit      = C_DecryptInit;
        result.C_Decrypt          = C_Decrypt;
        result.C_SignInit         = C_SignInit;
        result.C_Sign             = C_Sign;
        return result;
    }();
    *list = &functions;
    return CKR_OK;
}
}

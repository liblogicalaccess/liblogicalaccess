#include "pkcs11client.hpp"

#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <iomanip>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace logicalaccess
{
namespace pkcs11
{
#ifdef _WIN32
// The structures are packed on Windows, as the PKCS#11 specification requires.
static_assert(sizeof(CK_ATTRIBUTE) == 2 * sizeof(CK_ULONG) + sizeof(void *),
              "PKCS#11 structures must be packed on Windows");
static_assert(sizeof(CK_MECHANISM) == 2 * sizeof(CK_ULONG) + sizeof(void *),
              "PKCS#11 structures must be packed on Windows");
#endif

namespace
{
const char *errorName(CK_RV code)
{
#define LLA_PKCS11_ERROR(name)                                                                    \
    case name: return #name
    switch (code)
    {
        LLA_PKCS11_ERROR(CKR_CANCEL);
        LLA_PKCS11_ERROR(CKR_HOST_MEMORY);
        LLA_PKCS11_ERROR(CKR_SLOT_ID_INVALID);
        LLA_PKCS11_ERROR(CKR_GENERAL_ERROR);
        LLA_PKCS11_ERROR(CKR_FUNCTION_FAILED);
        LLA_PKCS11_ERROR(CKR_ARGUMENTS_BAD);
        LLA_PKCS11_ERROR(CKR_NEED_TO_CREATE_THREADS);
        LLA_PKCS11_ERROR(CKR_CANT_LOCK);
        LLA_PKCS11_ERROR(CKR_ATTRIBUTE_TYPE_INVALID);
        LLA_PKCS11_ERROR(CKR_ATTRIBUTE_VALUE_INVALID);
        LLA_PKCS11_ERROR(CKR_ACTION_PROHIBITED);
        LLA_PKCS11_ERROR(CKR_DATA_INVALID);
        LLA_PKCS11_ERROR(CKR_DATA_LEN_RANGE);
        LLA_PKCS11_ERROR(CKR_DEVICE_ERROR);
        LLA_PKCS11_ERROR(CKR_DEVICE_MEMORY);
        LLA_PKCS11_ERROR(CKR_DEVICE_REMOVED);
        LLA_PKCS11_ERROR(CKR_ENCRYPTED_DATA_INVALID);
        LLA_PKCS11_ERROR(CKR_ENCRYPTED_DATA_LEN_RANGE);
        LLA_PKCS11_ERROR(CKR_FUNCTION_CANCELED);
        LLA_PKCS11_ERROR(CKR_FUNCTION_NOT_SUPPORTED);
        LLA_PKCS11_ERROR(CKR_KEY_HANDLE_INVALID);
        LLA_PKCS11_ERROR(CKR_KEY_SIZE_RANGE);
        LLA_PKCS11_ERROR(CKR_KEY_TYPE_INCONSISTENT);
        LLA_PKCS11_ERROR(CKR_KEY_FUNCTION_NOT_PERMITTED);
        LLA_PKCS11_ERROR(CKR_MECHANISM_INVALID);
        LLA_PKCS11_ERROR(CKR_MECHANISM_PARAM_INVALID);
        LLA_PKCS11_ERROR(CKR_OBJECT_HANDLE_INVALID);
        LLA_PKCS11_ERROR(CKR_OPERATION_ACTIVE);
        LLA_PKCS11_ERROR(CKR_OPERATION_NOT_INITIALIZED);
        LLA_PKCS11_ERROR(CKR_PIN_INCORRECT);
        LLA_PKCS11_ERROR(CKR_PIN_INVALID);
        LLA_PKCS11_ERROR(CKR_PIN_LEN_RANGE);
        LLA_PKCS11_ERROR(CKR_PIN_EXPIRED);
        LLA_PKCS11_ERROR(CKR_PIN_LOCKED);
        LLA_PKCS11_ERROR(CKR_SESSION_CLOSED);
        LLA_PKCS11_ERROR(CKR_SESSION_COUNT);
        LLA_PKCS11_ERROR(CKR_SESSION_HANDLE_INVALID);
        LLA_PKCS11_ERROR(CKR_SESSION_PARALLEL_NOT_SUPPORTED);
        LLA_PKCS11_ERROR(CKR_SESSION_READ_ONLY);
        LLA_PKCS11_ERROR(CKR_SESSION_READ_WRITE_SO_EXISTS);
        LLA_PKCS11_ERROR(CKR_TOKEN_NOT_PRESENT);
        LLA_PKCS11_ERROR(CKR_TOKEN_NOT_RECOGNIZED);
        LLA_PKCS11_ERROR(CKR_TOKEN_WRITE_PROTECTED);
        LLA_PKCS11_ERROR(CKR_USER_ALREADY_LOGGED_IN);
        LLA_PKCS11_ERROR(CKR_USER_NOT_LOGGED_IN);
        LLA_PKCS11_ERROR(CKR_USER_PIN_NOT_INITIALIZED);
        LLA_PKCS11_ERROR(CKR_USER_TYPE_INVALID);
        LLA_PKCS11_ERROR(CKR_USER_ANOTHER_ALREADY_LOGGED_IN);
        LLA_PKCS11_ERROR(CKR_USER_TOO_MANY_TYPES);
        LLA_PKCS11_ERROR(CKR_BUFFER_TOO_SMALL);
        LLA_PKCS11_ERROR(CKR_CRYPTOKI_NOT_INITIALIZED);
        LLA_PKCS11_ERROR(CKR_CRYPTOKI_ALREADY_INITIALIZED);
        LLA_PKCS11_ERROR(CKR_LIBRARY_LOAD_FAILED);
        LLA_PKCS11_ERROR(CKR_FUNCTION_REJECTED);
    default: return code >= CKR_VENDOR_DEFINED ? "Vendor Defined Error" : "Unknown Error Code";
    }
#undef LLA_PKCS11_ERROR
}

std::string errorMessage(const std::string &operation, CK_RV code)
{
    std::ostringstream message;
    message << operation << " (PKCS EC: 0x" << std::setfill('0') << std::setw(8) << std::hex
            << code << ": " << errorName(code) << ")";
    return message.str();
}

constexpr uint8_t ASN1_OCTET_STRING = 0x04;
constexpr size_t P256_POINT_SIZE    = 65;
constexpr size_t MAX_SIGNATURE_SIZE = 132; // Of the largest curve, P-521

void check(CK_RV code, const std::string &operation)
{
    if (code != CKR_OK)
        throw Error(operation, code);
}

/// CK_ULONG only has 32 bits on Windows.
CK_ULONG toLength(size_t size)
{
    EXCEPTION_ASSERT_WITH_LOG(size <= (std::numeric_limits<CK_ULONG>::max)(),
                              LibLogicalAccessException, "Too much data for PKCS#11.");
    return static_cast<CK_ULONG>(size);
}

/// PKCS#11 has no const parameters, even for what is only read.
CK_BYTE_PTR readOnly(const ByteVector &data)
{
    return const_cast<CK_BYTE_PTR>(data.data());
}

template <typename T>
ByteVector rawValue(const T &value)
{
    const auto bytes = reinterpret_cast<const uint8_t *>(&value);
    return ByteVector(bytes, bytes + sizeof(value));
}

/// The result refers to the attributes, which must outlive it.
std::vector<CK_ATTRIBUTE> toNative(const PKCSAttributes &attributes)
{
    std::vector<CK_ATTRIBUTE> result;
    for (const auto &attribute : attributes)
    {
        CK_ATTRIBUTE native{};
        native.type       = attribute.first;
        native.pValue     = readOnly(attribute.second);
        native.ulValueLen = toLength(attribute.second.size());
        result.push_back(native);
    }
    return result;
}

PKCSAttributes newAesKey(const ByteVector &id, size_t length, const std::string &label)
{
    EXCEPTION_ASSERT_WITH_LOG(length == 16 || length == 24 || length == 32,
                              LibLogicalAccessException, "An AES key has 16, 24 or 32 bytes.");
    const auto yes = rawValue<CK_BBOOL>(CK_TRUE);
    const auto no  = rawValue<CK_BBOOL>(CK_FALSE);
    return {{CKA_CLASS, rawValue<CK_OBJECT_CLASS>(CKO_SECRET_KEY)},
            {CKA_KEY_TYPE, rawValue<CK_KEY_TYPE>(CKK_AES)},
            {CKA_ID, id},
            {CKA_LABEL, ByteVector(label.begin(), label.end())},
            {CKA_TOKEN, yes},
            {CKA_PRIVATE, yes},
            {CKA_SENSITIVE, yes},
            {CKA_EXTRACTABLE, no},
            {CKA_ENCRYPT, yes},
            {CKA_DECRYPT, yes}};
}

/// PKCS#11 pads its texts with spaces, and doesn't end them with a null character.
template <size_t Size>
std::string toString(const CK_UTF8CHAR (&text)[Size])
{
    std::string result(text, text + Size);
    result.erase(std::find(result.begin(), result.end(), '\0'), result.end());
    result.erase(result.find_last_not_of(' ') + 1);
    return result;
}

std::string cipherName(const std::string &operation, CK_MECHANISM_TYPE cipher)
{
    return operation + (cipher == CKM_AES_CBC ? " (AES)" : " (3DES)");
}

CK_MECHANISM toMechanism(CK_MECHANISM_TYPE cipher, const ByteVector &iv)
{
    CK_MECHANISM mechanism{};
    mechanism.mechanism      = cipher;
    mechanism.pParameter     = readOnly(iv);
    mechanism.ulParameterLen = toLength(iv.size());
    return mechanism;
}

/// Shared object that is unloaded when destroyed, unless it is kept.
class SharedObject
{
  public:
    explicit SharedObject(const std::string &path)
    {
#ifdef _WIN32
        handle_ = LoadLibraryA(path.c_str());
        const std::string error =
            handle_ ? "" : "LoadLibrary error " + std::to_string(GetLastError());
#else
        handle_                 = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        const char *reason      = handle_ ? nullptr : dlerror();
        const std::string error = reason ? reason : "";
#endif
        EXCEPTION_ASSERT_WITH_LOG(handle_, LibLogicalAccessException,
                                  "Cannot load the PKCS#11 library " + path + ": " + error);
    }

    ~SharedObject()
    {
        if (!handle_)
            return;
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }

    SharedObject(const SharedObject &)            = delete;
    SharedObject &operator=(const SharedObject &) = delete;

    CK_C_GetFunctionList functionListGetter() const
    {
#ifdef _WIN32
        return reinterpret_cast<CK_C_GetFunctionList>(
            GetProcAddress(handle_, "C_GetFunctionList"));
#else
        return reinterpret_cast<CK_C_GetFunctionList>(dlsym(handle_, "C_GetFunctionList"));
#endif
    }

    void keep()
    {
        handle_ = nullptr;
    }

  private:
#ifdef _WIN32
    HMODULE handle_;
#else
    void *handle_;
#endif
};
}

Error::Error(const std::string &operation, CK_RV code)
    : LibLogicalAccessException(errorMessage(operation, code))
    , code_(code)
{
}

Session::Session(const CK_FUNCTION_LIST &functions, CK_SLOT_ID slot, bool readWrite)
    : functions_(functions)
{
    const CK_FLAGS flags = CKF_SERIAL_SESSION | (readWrite ? CKF_RW_SESSION : 0);
    check(functions_.C_OpenSession(slot, flags, nullptr, nullptr, &handle_), "OpenSession");
}

Session::~Session()
{
    const CK_RV code = functions_.C_CloseSession(handle_);
    if (code != CKR_OK)
        LOG(LogLevel::WARNINGS) << errorMessage("CloseSession", code);
}

void Session::login(const std::string &password)
{
    const auto pin = reinterpret_cast<const CK_UTF8CHAR *>(password.data());
    check(functions_.C_Login(handle_, CKU_USER, const_cast<CK_UTF8CHAR_PTR>(pin),
                             toLength(password.size())),
          "Login");
}

void Session::logout()
{
    check(functions_.C_Logout(handle_), "Logout");
}

CK_OBJECT_HANDLE Session::findKey(const ByteVector &id)
{
    const auto keys = findObjects({{CKA_ID, id}});
    return keys.empty() ? CK_INVALID_HANDLE : keys.front();
}

CK_OBJECT_HANDLE Session::findPrivateKey(const ByteVector &id)
{
    const auto keys =
        findObjects({{CKA_CLASS, rawValue<CK_OBJECT_CLASS>(CKO_PRIVATE_KEY)}, {CKA_ID, id}});
    return keys.empty() ? CK_INVALID_HANDLE : keys.front();
}

std::vector<CK_OBJECT_HANDLE> Session::findObjects(const PKCSAttributes &attributes)
{
    auto native = toNative(attributes);
    check(functions_.C_FindObjectsInit(handle_, native.data(), toLength(native.size())),
          "FindObjectsInit");

    std::vector<CK_OBJECT_HANDLE> objects;
    CK_OBJECT_HANDLE found[32];
    CK_ULONG count = 0;
    do
    {
        check(functions_.C_FindObjects(handle_, found, 32, &count), "FindObjects");
        objects.insert(objects.end(), found, found + (std::min<CK_ULONG>)(count, 32));
    } while (count != 0);
    check(functions_.C_FindObjectsFinal(handle_), "FindObjectsFinal");
    return objects;
}

PKCSAttributes Session::getAttributes(CK_OBJECT_HANDLE object,
                                      const std::vector<unsigned long> &types)
{
    PKCSAttributes result;
    for (const auto type : types)
    {
        // Their values contain pointers.
        EXCEPTION_ASSERT_WITH_LOG(!(type & CKF_ARRAY_ATTRIBUTE), LibLogicalAccessException,
                                  "The PKCS#11 array attributes are not supported.");

        // One at a time, as a missing one makes the whole call fail. Get the length first.
        CK_ATTRIBUTE attribute{};
        attribute.type = type;
        CK_RV code     = functions_.C_GetAttributeValue(handle_, object, &attribute, 1);
        if (code == CKR_ATTRIBUTE_SENSITIVE || code == CKR_ATTRIBUTE_TYPE_INVALID ||
            (code == CKR_OK && attribute.ulValueLen == CK_UNAVAILABLE_INFORMATION))
            continue;
        check(code, "GetAttributeValue");

        ByteVector value(attribute.ulValueLen);
        if (!value.empty())
        {
            attribute.pValue = value.data();
            check(functions_.C_GetAttributeValue(handle_, object, &attribute, 1),
                  "GetAttributeValue");
            EXCEPTION_ASSERT_WITH_LOG(attribute.ulValueLen <= value.size(),
                                      LibLogicalAccessException,
                                      "Unexpected length of a PKCS#11 attribute.");
            value.resize(attribute.ulValueLen);
        }
        result[type] = std::move(value);
    }
    return result;
}

void Session::generateAesKey(const ByteVector &id, size_t length, const std::string &label)
{
    auto attributes = newAesKey(id, length, label);
    attributes[CKA_VALUE_LEN] = rawValue(toLength(length));

    auto native = toNative(attributes);
    CK_MECHANISM mechanism{};
    mechanism.mechanism  = CKM_AES_KEY_GEN;
    CK_OBJECT_HANDLE key = CK_INVALID_HANDLE;
    check(functions_.C_GenerateKey(handle_, &mechanism, native.data(), toLength(native.size()),
                                   &key),
          "GenerateKey (AES)");
}

void Session::importAesKey(const ByteVector &id, const ByteVector &value,
                           const std::string &label)
{
    const auto attributes = newAesKey(id, value.size(), label);
    auto native           = toNative(attributes);

    // Not added to the attributes, to avoid a copy of the key.
    CK_ATTRIBUTE secret{};
    secret.type       = CKA_VALUE;
    secret.pValue     = readOnly(value);
    secret.ulValueLen = toLength(value.size());
    native.push_back(secret);

    CK_OBJECT_HANDLE key = CK_INVALID_HANDLE;
    check(functions_.C_CreateObject(handle_, native.data(), toLength(native.size()), &key),
          "CreateObject (AES)");
}

void Session::deleteKey(const ByteVector &id)
{
    const auto keys =
        findObjects({{CKA_CLASS, rawValue<CK_OBJECT_CLASS>(CKO_SECRET_KEY)}, {CKA_ID, id}});
    EXCEPTION_ASSERT_WITH_LOG(!keys.empty(), LibLogicalAccessException,
                              "No PKCS#11 secret key has this identity.");
    EXCEPTION_ASSERT_WITH_LOG(keys.size() == 1, LibLogicalAccessException,
                              "Several PKCS#11 secret keys have this identity.");
    check(functions_.C_DestroyObject(handle_, keys.front()), "DestroyObject");
}

ByteVector Session::encrypt(CK_MECHANISM_TYPE cipher, const ByteVector &data,
                            const ByteVector &iv, CK_OBJECT_HANDLE key)
{
    const auto operation   = cipherName("Encrypt", cipher);
    CK_MECHANISM mechanism = toMechanism(cipher, iv);
    check(functions_.C_EncryptInit(handle_, &mechanism, key), operation);

    ByteVector result(data.size());
    CK_ULONG length = toLength(result.size());
    check(functions_.C_Encrypt(handle_, readOnly(data), toLength(data.size()), result.data(),
                               &length),
          operation);
    EXCEPTION_ASSERT_WITH_LOG(length == data.size(), LibLogicalAccessException,
                              "Unexpected length of the data encrypted by the PKCS#11 token.");
    return result;
}

ByteVector Session::decrypt(CK_MECHANISM_TYPE cipher, const ByteVector &data,
                            const ByteVector &iv, CK_OBJECT_HANDLE key)
{
    const auto operation   = cipherName("Decrypt", cipher);
    CK_MECHANISM mechanism = toMechanism(cipher, iv);
    check(functions_.C_DecryptInit(handle_, &mechanism, key), operation);

    ByteVector result(data.size());
    CK_ULONG length  = toLength(result.size());
    const CK_RV code = functions_.C_Decrypt(handle_, readOnly(data), toLength(data.size()),
                                            result.data(), &length);
    if (code != CKR_OK || length != data.size())
        security::secureZeroBuffer(result);
    check(code, operation);
    EXCEPTION_ASSERT_WITH_LOG(length == data.size(), LibLogicalAccessException,
                              "Unexpected length of the data decrypted by the PKCS#11 token.");
    return result;
}

ByteVector Session::sign(const ByteVector &digest, CK_OBJECT_HANDLE key)
{
    CK_MECHANISM mechanism{};
    mechanism.mechanism = CKM_ECDSA;
    check(functions_.C_SignInit(handle_, &mechanism, key), "Sign (ECDSA)");

    ByteVector result(MAX_SIGNATURE_SIZE);
    CK_ULONG length = toLength(result.size());
    check(functions_.C_Sign(handle_, readOnly(digest), toLength(digest.size()), result.data(),
                            &length),
          "Sign (ECDSA)");
    EXCEPTION_ASSERT_WITH_LOG(length <= result.size(), LibLogicalAccessException,
                              "Unexpected length of the signature of the PKCS#11 token.");
    result.resize(length);
    return result;
}

ByteVector Session::getECPublicKey(const ByteVector &id, CK_OBJECT_HANDLE privateKey)
{
    auto objects =
        findObjects({{CKA_CLASS, rawValue<CK_OBJECT_CLASS>(CKO_PUBLIC_KEY)}, {CKA_ID, id}});
    objects.push_back(privateKey);
    for (const auto object : objects)
    {
        const auto attributes = getAttributes(object, {CKA_EC_POINT});
        const auto point      = attributes.find(CKA_EC_POINT);
        if (point == attributes.end() || point->second.empty())
            continue;

        // An ASN.1 octet string, but some tokens give the point itself. Both start with the
        // same byte, so the length tells which one it is.
        const auto &value    = point->second;
        const bool isEncoded = value.size() == P256_POINT_SIZE + 2 &&
                               value[0] == ASN1_OCTET_STRING && value[1] == P256_POINT_SIZE;
        return isEncoded ? ByteVector(value.begin() + 2, value.end()) : value;
    }
    // Tokens hide their objects, instead of reporting an error, if the login is lost.
    if (findPrivateKey(id) == CK_INVALID_HANDLE)
        throw Error("FindObjects", CKR_USER_NOT_LOGGED_IN);
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "The PKCS#11 token doesn't have the public key of this private "
                             "key. It must be set on the key.");
}

Library::Library(const CK_FUNCTION_LIST &functions)
    : functions_(functions)
{
}

std::shared_ptr<Library> Library::get(const std::string &path)
{
    // Never destroyed, as contexts with a static lifetime may outlive them.
    static auto &mutex     = *new std::mutex;
    static auto &libraries = *new std::map<std::string, std::shared_ptr<Library>>;

    std::lock_guard<std::mutex> lock(mutex);
    const auto known = libraries.find(path);
    if (known != libraries.end())
        return known->second;

    SharedObject sharedObject(path);
    const auto getFunctionList = sharedObject.functionListGetter();
    EXCEPTION_ASSERT_WITH_LOG(getFunctionList, LibLogicalAccessException,
                              "Not a PKCS#11 library: " + path);
    CK_FUNCTION_LIST_PTR functions = nullptr;
    check(getFunctionList(&functions), "GetFunctionList");
    EXCEPTION_ASSERT_WITH_LOG(functions, LibLogicalAccessException,
                              "The PKCS#11 library has no functions: " + path);

    // PKCS#11 has a single state per shared object, however its path is written.
    for (const auto &other : libraries)
    {
        if (&other.second->functions_ == functions)
        {
            const auto library = other.second;
            libraries[path]    = library;
            return library;
        }
    }

    // Without this flag, the library may assume that we only use a single thread.
    CK_C_INITIALIZE_ARGS args{};
    args.flags       = CKF_OS_LOCKING_OK;
    const CK_RV code = functions->C_Initialize(&args);
    if (code == CKR_CRYPTOKI_ALREADY_INITIALIZED)
        LOG(LogLevel::INFOS) << "The PKCS#11 library is already initialized: " << path;
    else
        check(code, "Initialisation Error");

    // It can't be unloaded once it is initialized.
    sharedObject.keep();
    const std::shared_ptr<Library> library(new Library(*functions));
    libraries[path] = library;
    return library;
}

std::unique_ptr<Session> Library::openSession(CK_SLOT_ID slot, bool readWrite) const
{
    return std::make_unique<Session>(functions_, slot, readWrite);
}

std::vector<PKCSSlot> Library::getSlots() const
{
    std::vector<CK_SLOT_ID> ids;
    CK_RV code;
    do
    {
        // A reader may be connected between the two calls.
        CK_ULONG count = 0;
        check(functions_.C_GetSlotList(CK_FALSE, nullptr, &count), "GetSlotList");
        ids.resize(count);
        if (ids.empty())
            return {};
        code = functions_.C_GetSlotList(CK_FALSE, ids.data(), &count);
        if (code == CKR_OK)
            ids.resize((std::min<size_t>)(count, ids.size()));
    } while (code == CKR_BUFFER_TOO_SMALL);
    check(code, "GetSlotList");

    std::vector<PKCSSlot> slots;
    for (const auto id : ids)
    {
        CK_SLOT_INFO info{};
        check(functions_.C_GetSlotInfo(id, &info), "GetSlotInfo");
        PKCSSlot slot;
        slot.id           = id;
        slot.description  = toString(info.slotDescription);
        slot.manufacturer = toString(info.manufacturerID);

        if (info.flags & CKF_TOKEN_PRESENT)
        {
            CK_TOKEN_INFO token{};
            code = functions_.C_GetTokenInfo(id, &token);
            if (code == CKR_OK)
            {
                slot.hasToken          = true;
                slot.tokenLabel        = toString(token.label);
                slot.tokenManufacturer = toString(token.manufacturerID);
                slot.tokenModel        = toString(token.model);
                slot.tokenSerialNumber = toString(token.serialNumber);
                slot.tokenFlags        = token.flags;
            }
            else if (code != CKR_TOKEN_NOT_PRESENT && code != CKR_TOKEN_NOT_RECOGNIZED &&
                     code != CKR_DEVICE_REMOVED)
                check(code, "GetTokenInfo");
        }
        slots.push_back(slot);
    }
    return slots;
}
}
}

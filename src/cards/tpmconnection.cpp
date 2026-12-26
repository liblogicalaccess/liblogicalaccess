/**
 * \file tpmconnection.cpp
 * \brief Connection to a TPM. Internal to the library.
 */

#include "tpmconnection.hpp"

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#ifdef LLA_BUILD_TPM
#include <tss2/tss2_esys.h>
#include <tss2/tss2_tctildr.h>
#include <algorithm>
#include <sstream>

namespace logicalaccess
{
namespace
{
constexpr size_t P256_NUMBER_SIZE = 32;

class TpmException : public LibLogicalAccessException
{
  public:
    TpmException(const std::string &message, TSS2_RC rc)
        : LibLogicalAccessException(message)
        , code(rc)
    {
    }

    const TSS2_RC code;
};

void checkTpm(TSS2_RC rc, const char *operation)
{
    if (rc != TSS2_RC_SUCCESS)
    {
        std::ostringstream message;
        message << operation << " failed (TPM/TSS error 0x" << std::hex << rc << ")";
        LOG(LogLevel::ERRORS) << message.str();
        throw TpmException(message.str(), rc);
    }
}

/**
 * Whether the TPM reported an error about a handle, session or parameter, ignoring which one.
 */
bool isTpmError(TSS2_RC rc, TPM2_RC expected)
{
    constexpr TSS2_RC ERROR_MASK = TPM2_RC_FMT1 | 0x3F;
    return (rc & TSS2_RC_LAYER_MASK) == TSS2_TPM_RC_LAYER && (rc & TPM2_RC_FMT1) != 0 &&
           (rc & ERROR_MASK) == expected;
}

bool isAuthorizationRejected(TSS2_RC rc)
{
    return isTpmError(rc, TPM2_RC_AUTH_FAIL) || isTpmError(rc, TPM2_RC_BAD_AUTH);
}

/**
 * Whether what we kept from previous operations may be the cause of the error.
 */
bool isConnectionLost(TSS2_RC rc)
{
    return (rc & TSS2_RC_LAYER_MASK) == TSS2_TCTI_RC_LAYER || isTpmError(rc, TPM2_RC_HANDLE);
}

template <typename T> struct EsysDeleter
{
    void operator()(T *value) const { Esys_Free(value); }
};

struct SecureOutputDeleter
{
    void operator()(TPM2B_MAX_BUFFER *value) const
    {
        if (value)
            OPENSSL_cleanse(value, sizeof(*value));
        Esys_Free(value);
    }
};

struct TpmState
{
    TSS2_TCTI_CONTEXT *transport = nullptr;
    ESYS_CONTEXT *context = nullptr;
    ESYS_TR key = ESYS_TR_NONE;

    ~TpmState()
    {
        // This also releases the references to the keys.
        if (context)
            Esys_Finalize(&context);
        if (transport)
            Tss2_TctiLdr_Finalize(&transport);
    }
};

struct AuthorizationSession
{
    explicit AuthorizationSession(ESYS_CONTEXT *esys)
        : context(esys)
    {
    }

    ~AuthorizationSession()
    {
        if (handle == ESYS_TR_NONE)
            return;
        const auto rc = Esys_FlushContext(context, handle);
        if (rc != TSS2_RC_SUCCESS)
            LOG(LogLevel::ERRORS) << "Failed to flush TPM session: " << rc;
    }

    ESYS_CONTEXT *context;
    ESYS_TR handle = ESYS_TR_NONE;
};

/**
 * Removes the authorization from the key reference after use.
 */
struct KeyAuthorization
{
    KeyAuthorization(ESYS_CONTEXT *esys, ESYS_TR keyHandle, const TPM2B_AUTH &value)
        : context(esys)
        , key(keyHandle)
    {
        checkTpm(Esys_TR_SetAuth(context, key, &value), "Setting TPM key authorization");
    }

    ~KeyAuthorization()
    {
        const TPM2B_AUTH empty{};
        if (Esys_TR_SetAuth(context, key, &empty) != TSS2_RC_SUCCESS)
            LOG(LogLevel::ERRORS) << "Failed to clear the TPM key authorization.";
    }

    ESYS_CONTEXT *context;
    ESYS_TR key;
};

struct AuthGuard
{
    TPM2B_AUTH value{};
    ~AuthGuard() { OPENSSL_cleanse(&value, sizeof(value)); }
};

bool matchesName(ESYS_CONTEXT *context, ESYS_TR key, const ByteVector &expected)
{
    TPM2B_NAME *rawName = nullptr;
    checkTpm(Esys_TR_GetName(context, key, &rawName), "Reading TPM key name");
    std::unique_ptr<TPM2B_NAME, EsysDeleter<TPM2B_NAME>> name(rawName);
    EXCEPTION_ASSERT_WITH_LOG(name && name->size <= sizeof(name->name),
                              LibLogicalAccessException, "Invalid TPM key name.");
    return name->size == expected.size() &&
           CRYPTO_memcmp(name->name, expected.data(), name->size) == 0;
}

void openKey(TpmState &tpm, TPM2_HANDLE handle)
{
    checkTpm(Esys_TR_FromTPMPublic(tpm.context, handle, ESYS_TR_NONE, ESYS_TR_NONE,
                                  ESYS_TR_NONE, &tpm.key), "Opening TPM key");
}

void findKeyByName(TpmState &tpm, const ByteVector &expected)
{
    TPM2_HANDLE next = TPM2_PERSISTENT_FIRST;
    TPM2_HANDLE match = 0;
    while (next <= TPM2_PERSISTENT_LAST)
    {
        TPMI_YES_NO more = TPM2_NO;
        TPMS_CAPABILITY_DATA *rawCapabilities = nullptr;
        checkTpm(Esys_GetCapability(tpm.context, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE,
                                    TPM2_CAP_HANDLES, next, TPM2_MAX_CAP_HANDLES,
                                    &more, &rawCapabilities), "Listing persistent TPM keys");
        std::unique_ptr<TPMS_CAPABILITY_DATA, EsysDeleter<TPMS_CAPABILITY_DATA>>
            capabilities(rawCapabilities);
        EXCEPTION_ASSERT_WITH_LOG(capabilities && capabilities->capability == TPM2_CAP_HANDLES &&
                                  capabilities->data.handles.count <= TPM2_MAX_CAP_HANDLES &&
                                  (!more || capabilities->data.handles.count != 0),
                                  LibLogicalAccessException,
                                  "Invalid TPM persistent handle list.");
        const auto &handles = capabilities->data.handles;
        for (UINT32 i = 0; i < handles.count; ++i)
        {
            const auto handle = handles.handle[i];
            EXCEPTION_ASSERT_WITH_LOG(handle >= next && handle <= TPM2_PERSISTENT_LAST,
                                      LibLogicalAccessException,
                                      "Invalid TPM persistent handle list.");
            next = handle + 1;
            openKey(tpm, handle);
            if (matchesName(tpm.context, tpm.key, expected))
            {
                EXCEPTION_ASSERT_WITH_LOG(match == 0, LibLogicalAccessException,
                                          "Multiple persistent TPM keys match the configured name.");
                match = handle;
            }
            checkTpm(Esys_TR_Close(tpm.context, &tpm.key), "Closing TPM key reference");
        }
        if (!more)
            break;
    }
    EXCEPTION_ASSERT_WITH_LOG(match != 0, LibLogicalAccessException,
                              "No persistent TPM key matches the configured name.");
    openKey(tpm, match);
    EXCEPTION_ASSERT_WITH_LOG(matchesName(tpm.context, tpm.key, expected),
                              LibLogicalAccessException,
                              "TPM key name changed during lookup.");
}
struct TpmKey
{
    ESYS_TR handle;
    TPMT_PUBLIC area;
};

TpmKey findKey(TpmState &tpm, uint32_t handle, const ByteVector &objectName)
{
    tpm.key = ESYS_TR_NONE;
    if (handle != 0)
    {
        openKey(tpm, handle);
        EXCEPTION_ASSERT_WITH_LOG(objectName.empty() ||
                                  matchesName(tpm.context, tpm.key, objectName),
                                  LibLogicalAccessException,
                                  "TPM key name does not match the configured name.");
    }
    else
    {
        findKeyByName(tpm, objectName);
    }

    TPM2B_PUBLIC *rawPublic = nullptr;
    checkTpm(Esys_ReadPublic(tpm.context, tpm.key, ESYS_TR_NONE, ESYS_TR_NONE,
                             ESYS_TR_NONE, &rawPublic, nullptr, nullptr), "Reading TPM key properties");
    std::unique_ptr<TPM2B_PUBLIC, EsysDeleter<TPM2B_PUBLIC>> publicKey(rawPublic);
    EXCEPTION_ASSERT_WITH_LOG(publicKey, LibLogicalAccessException,
                              "Invalid TPM key properties.");
    return {tpm.key, publicKey->publicArea};
}

void checkAESKey(const TPMT_PUBLIC &area, size_t length, bool encrypt)
{
    EXCEPTION_ASSERT_WITH_LOG(area.type == TPM2_ALG_SYMCIPHER, LibLogicalAccessException,
                              "TPM key is not a symmetric cipher key.");
    const auto &symmetric = area.parameters.symDetail.sym;
    const auto required = encrypt ? TPMA_OBJECT_SIGN_ENCRYPT : TPMA_OBJECT_DECRYPT;
    EXCEPTION_ASSERT_WITH_LOG(symmetric.algorithm == TPM2_ALG_AES &&
                              (symmetric.mode.aes == TPM2_ALG_NULL || symmetric.mode.aes == TPM2_ALG_CBC) &&
                              (area.objectAttributes & TPMA_OBJECT_RESTRICTED) == 0 &&
                              (area.objectAttributes & TPMA_OBJECT_USERWITHAUTH) != 0 &&
                              (area.objectAttributes & required) != 0 &&
                              symmetric.keyBits.aes / 8U == length,
                              LibLogicalAccessException, "TPM key does not permit the requested AES-CBC operation.");
}

void checkP256Key(const TPMT_PUBLIC &area)
{
    EXCEPTION_ASSERT_WITH_LOG(area.type == TPM2_ALG_ECC &&
                                  area.parameters.eccDetail.curveID == TPM2_ECC_NIST_P256,
                              LibLogicalAccessException, "TPM key is not a P-256 key.");
}

/// The TPM can leave out the first zeros of the numbers.
void appendNumber(ByteVector &data, const TPM2B_ECC_PARAMETER &number)
{
    EXCEPTION_ASSERT_WITH_LOG(number.size <= P256_NUMBER_SIZE, LibLogicalAccessException,
                              "Invalid length of a TPM P-256 number.");
    data.insert(data.end(), P256_NUMBER_SIZE - number.size, 0x00);
    data.insert(data.end(), number.buffer, number.buffer + number.size);
}

/// Prove to the TPM that we know the authorization of the key, without sending it.
void startSession(AuthorizationSession &session, ESYS_TR key, TPMA_SESSION flags)
{
    TPMT_SYM_DEF sessionCipher{};
    sessionCipher.algorithm = TPM2_ALG_AES;
    sessionCipher.keyBits.aes = 128;
    sessionCipher.mode.aes = TPM2_ALG_CFB;
    checkTpm(Esys_StartAuthSession(session.context, ESYS_TR_NONE, key, ESYS_TR_NONE,
                                   ESYS_TR_NONE, ESYS_TR_NONE, nullptr, TPM2_SE_HMAC,
                                   &sessionCipher, TPM2_ALG_SHA256, &session.handle),
             "Starting TPM authorization session");
    checkTpm(Esys_TRSess_SetAttributes(session.context, session.handle, flags, flags),
             "Configuring TPM authorization session");
}

ByteVector runECDSA(ESYS_CONTEXT *context, const TpmKey &key, const TPM2B_AUTH &authorization,
                    const ByteVector &digest)
{
    checkP256Key(key.area);
    const auto &keyScheme = key.area.parameters.eccDetail.scheme;
    EXCEPTION_ASSERT_WITH_LOG(
        (key.area.objectAttributes & TPMA_OBJECT_SIGN_ENCRYPT) != 0 &&
            (key.area.objectAttributes & TPMA_OBJECT_USERWITHAUTH) != 0 &&
            (key.area.objectAttributes & TPMA_OBJECT_RESTRICTED) == 0 &&
            (keyScheme.scheme == TPM2_ALG_NULL ||
             (keyScheme.scheme == TPM2_ALG_ECDSA &&
              keyScheme.details.ecdsa.hashAlg == TPM2_ALG_SHA256)),
        LibLogicalAccessException, "TPM key does not permit ECDSA signatures with SHA-256.");

    // Destroyed after the session.
    KeyAuthorization keyAuthorization(context, key.handle, authorization);
    AuthorizationSession session(context);
    startSession(session, key.handle, TPMA_SESSION_CONTINUESESSION);

    TPM2B_DIGEST input{};
    input.size = static_cast<UINT16>(digest.size());
    std::copy(digest.begin(), digest.end(), input.buffer);
    TPMT_SIG_SCHEME scheme{};
    scheme.scheme                = TPM2_ALG_ECDSA;
    scheme.details.ecdsa.hashAlg = TPM2_ALG_SHA256;
    // Empty: the TPM didn't compute the digest.
    TPMT_TK_HASHCHECK ticket{};
    ticket.tag       = TPM2_ST_HASHCHECK;
    ticket.hierarchy = TPM2_RH_NULL;

    TPMT_SIGNATURE *rawSignature = nullptr;
    checkTpm(Esys_Sign(context, key.handle, session.handle, ESYS_TR_NONE, ESYS_TR_NONE,
                       &input, &scheme, &ticket, &rawSignature),
             "TPM ECDSA signature");
    const std::unique_ptr<TPMT_SIGNATURE, EsysDeleter<TPMT_SIGNATURE>> signature(rawSignature);
    EXCEPTION_ASSERT_WITH_LOG(signature && signature->sigAlg == TPM2_ALG_ECDSA,
                              LibLogicalAccessException, "Invalid TPM ECDSA signature.");
    ByteVector result;
    appendNumber(result, signature->signature.ecdsa.signatureR);
    appendNumber(result, signature->signature.ecdsa.signatureS);
    return result;
}

ByteVector runAES(ESYS_CONTEXT *context, ESYS_TR key, const TPM2B_AUTH &authorization,
                  const ByteVector &data, const ByteVector &iv, bool encrypt)
{
    // Destroyed after the session.
    KeyAuthorization keyAuthorization(context, key, authorization);
    AuthorizationSession session(context);
    startSession(session, key, TPMA_SESSION_CONTINUESESSION | TPMA_SESSION_DECRYPT |
                                   TPMA_SESSION_ENCRYPT);

    TPM2B_IV currentIv{};
    currentIv.size = 16;
    std::copy(iv.begin(), iv.end(), currentIv.buffer);
    ByteVector result;
    result.reserve(data.size());
    for (size_t offset = 0; offset < data.size(); offset += 16)
    {
        TPM2B_MAX_BUFFER input{};
        input.size = 16;
        std::copy_n(data.begin() + offset, 16, input.buffer);
        TPM2B_MAX_BUFFER *rawOutput = nullptr;
        TPM2B_IV *rawIv = nullptr;
        const auto rc = Esys_EncryptDecrypt2(context, key, session.handle,
                                              ESYS_TR_NONE, ESYS_TR_NONE, &input,
                                              encrypt ? TPM2_NO : TPM2_YES, TPM2_ALG_CBC,
                                              &currentIv, &rawOutput, &rawIv);
        OPENSSL_cleanse(&input, sizeof(input));
        std::unique_ptr<TPM2B_MAX_BUFFER, SecureOutputDeleter> output(rawOutput);
        std::unique_ptr<TPM2B_IV, EsysDeleter<TPM2B_IV>> nextIv(rawIv);
        checkTpm(rc, "TPM AES-CBC operation");
        EXCEPTION_ASSERT_WITH_LOG(output && output->size == 16 && nextIv && nextIv->size == 16,
                                  LibLogicalAccessException, "Invalid TPM AES-CBC response.");
        result.insert(result.end(), output->buffer, output->buffer + output->size);
        currentIv = *nextIv;
    }
    return result;
}
}

struct TPMConnection::Session
{
    TpmState tpm;
    std::map<KeyId, TpmKey> keys;
};

void TPMConnection::open()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (session_)
        return;
    std::unique_ptr<Session> session(new Session);
    checkTpm(Tss2_TctiLdr_Initialize("tbs", &session->tpm.transport), "Initializing TPM TBS transport");
    checkTpm(Esys_Initialize(&session->tpm.context, session->tpm.transport, nullptr), "Initializing TPM ESAPI");
    session_ = std::move(session);
}

ByteVector TPMConnection::aesCrypt(const KeyReference &key, const ByteVector &authorization,
                                   size_t keyLength, const ByteVector &data,
                                   const ByteVector &iv, bool encrypt)
{
    EXCEPTION_ASSERT_WITH_LOG((keyLength == 16 || keyLength == 32) && iv.size() == 16 &&
                              data.size() % 16 == 0,
                              LibLogicalAccessException, "Invalid TPM AES key, IV or data length.");
    return run(key, &authorization, [&](const TpmKey &found, const TPM2B_AUTH &auth) {
        checkAESKey(found.area, keyLength, encrypt);
        return runAES(session_->tpm.context, found.handle, auth, data, iv, encrypt);
    }, !data.empty());
}

ByteVector TPMConnection::ecdsaSign(const KeyReference &key, const ByteVector &authorization,
                                    const ByteVector &digest)
{
    EXCEPTION_ASSERT_WITH_LOG(digest.size() == TPM2_SHA256_DIGEST_SIZE,
                              LibLogicalAccessException, "The digest to sign has 32 bytes.");
    return run(key, &authorization, [&](const TpmKey &found, const TPM2B_AUTH &auth) {
        return runECDSA(session_->tpm.context, found, auth, digest);
    });
}

ByteVector TPMConnection::getECPublicKey(const KeyReference &key)
{
    return run(key, nullptr, [](const TpmKey &found, const TPM2B_AUTH &) {
        checkP256Key(found.area);
        ByteVector result = {0x04};
        appendNumber(result, found.area.unique.ecc.x);
        appendNumber(result, found.area.unique.ecc.y);
        return result;
    });
}

template <typename Operation>
ByteVector TPMConnection::run(const KeyReference &key, const ByteVector *authorization,
                              const Operation &operation, bool isNeeded)
{
    EXCEPTION_ASSERT_WITH_LOG((key.handle != 0 || !key.objectName.empty()) &&
                              (key.handle == 0 ||
                               (key.handle >= TPM2_PERSISTENT_FIRST && key.handle <= TPM2_PERSISTENT_LAST)) &&
                              key.objectName.size() <= sizeof(TPM2B_NAME{}.name),
                              LibLogicalAccessException, "A valid persistent TPM handle or object name is required.");
    AuthGuard auth;
    if (authorization)
    {
        EXCEPTION_ASSERT_WITH_LOG(!authorization->empty() &&
                                  authorization->size() <= sizeof(auth.value.buffer),
                                  LibLogicalAccessException, "A nonempty TPM key authorization is required.");
        auth.value.size = static_cast<UINT16>(authorization->size());
        std::copy(authorization->begin(), authorization->end(), auth.value.buffer);
    }

    if (!isNeeded)
        return {};

    const KeyId id(key.handle, key.objectName);
    for (;;)
    {
        const bool reused = isOpen();
        open();

        std::lock_guard<std::mutex> lock(mutex_);
        const auto rejected = rejectedAuthorizations_.find(id);
        EXCEPTION_ASSERT_WITH_LOG(!authorization || rejected == rejectedAuthorizations_.end() ||
                                  rejected->second != *authorization,
                                  LibLogicalAccessException,
                                  "The TPM already rejected this key authorization. It is not tried "
                                  "again, to avoid a lockout.");
        if (!session_)
            continue; // Closed by another thread in the meantime.
        try
        {
            auto known = session_->keys.find(id);
            if (known == session_->keys.end())
                known = session_->keys.emplace(id, findKey(session_->tpm, key.handle, key.objectName)).first;

            return operation(known->second, auth.value);
        }
        catch (const TpmException &e)
        {
            session_.reset();
            if (authorization && isAuthorizationRejected(e.code))
                rejectedAuthorizations_[id] = *authorization;
            if (!reused || !isConnectionLost(e.code))
                throw;
            LOG(LogLevel::WARNINGS) << "TPM connection lost, connecting again: " << e.what();
        }
        catch (...)
        {
            session_.reset();
            throw;
        }
    }
}
#else
namespace logicalaccess
{
struct TPMConnection::Session
{
};

void TPMConnection::open()
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "TPM support is not enabled in this build.");
}

ByteVector TPMConnection::aesCrypt(const KeyReference &, const ByteVector &, size_t,
                                   const ByteVector &, const ByteVector &, bool)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "TPM support is not enabled in this build.");
}

ByteVector TPMConnection::ecdsaSign(const KeyReference &, const ByteVector &, const ByteVector &)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "TPM support is not enabled in this build.");
}

ByteVector TPMConnection::getECPublicKey(const KeyReference &)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "TPM support is not enabled in this build.");
}
#endif

TPMConnection::TPMConnection() = default;

TPMConnection::~TPMConnection()
{
    forgetRejectedAuthorizations();
}

void TPMConnection::close()
{
    std::lock_guard<std::mutex> lock(mutex_);
    session_.reset();
    forgetRejectedAuthorizations();
}

bool TPMConnection::isOpen() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return session_ != nullptr;
}

void TPMConnection::forgetRejectedAuthorizations()
{
    for (auto &rejected : rejectedAuthorizations_)
        security::secureZeroBuffer(rejected.second);
    rejectedAuthorizations_.clear();
}
}

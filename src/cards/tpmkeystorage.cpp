#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <boost/property_tree/ptree.hpp>

#ifdef LLA_BUILD_TPM
#include <tss2/tss2_esys.h>
#include <tss2/tss2_tctildr.h>
#include <algorithm>
#include <iomanip>
#include <sstream>

namespace
{
void checkTpm(TSS2_RC rc, const char *operation)
{
    if (rc != TSS2_RC_SUCCESS)
    {
        std::ostringstream message;
        message << operation << " failed (TPM/TSS error 0x" << std::hex << rc << ")";
        THROW_EXCEPTION_WITH_LOG(logicalaccess::LibLogicalAccessException, message.str());
    }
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

struct TpmContext
{
    TSS2_TCTI_CONTEXT *transport = nullptr;
    ESYS_CONTEXT *context = nullptr;
    ESYS_TR key = ESYS_TR_NONE;
    ESYS_TR session = ESYS_TR_NONE;

    ~TpmContext()
    {
        if (context && session != ESYS_TR_NONE)
        {
            const auto rc = Esys_FlushContext(context, session);
            if (rc != TSS2_RC_SUCCESS)
                LOG(logicalaccess::LogLevel::ERRORS) << "Failed to flush TPM session: " << rc;
        }
        if (context && key != ESYS_TR_NONE)
        {
            const auto rc = Esys_TR_Close(context, &key);
            if (rc != TSS2_RC_SUCCESS)
                LOG(logicalaccess::LogLevel::ERRORS) << "Failed to close TPM key reference: " << rc;
        }
        if (context)
            Esys_Finalize(&context);
        if (transport)
            Tss2_TctiLdr_Finalize(&transport);
    }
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
                              logicalaccess::LibLogicalAccessException, "Invalid TPM key name.");
    return name->size == expected.size() &&
           CRYPTO_memcmp(name->name, expected.data(), name->size) == 0;
}

void openKey(TpmContext &tpm, TPM2_HANDLE handle)
{
    checkTpm(Esys_TR_FromTPMPublic(tpm.context, handle, ESYS_TR_NONE, ESYS_TR_NONE,
                                  ESYS_TR_NONE, &tpm.key), "Opening TPM key");
}

void findKeyByName(TpmContext &tpm, const ByteVector &expected)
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
                                  logicalaccess::LibLogicalAccessException,
                                  "Invalid TPM persistent handle list.");
        const auto &handles = capabilities->data.handles;
        for (UINT32 i = 0; i < handles.count; ++i)
        {
            const auto handle = handles.handle[i];
            EXCEPTION_ASSERT_WITH_LOG(handle >= next && handle <= TPM2_PERSISTENT_LAST,
                                      logicalaccess::LibLogicalAccessException,
                                      "Invalid TPM persistent handle list.");
            next = handle + 1;
            openKey(tpm, handle);
            if (matchesName(tpm.context, tpm.key, expected))
            {
                EXCEPTION_ASSERT_WITH_LOG(match == 0, logicalaccess::LibLogicalAccessException,
                                          "Multiple persistent TPM keys match the configured name.");
                match = handle;
            }
            checkTpm(Esys_TR_Close(tpm.context, &tpm.key), "Closing TPM key reference");
        }
        if (!more)
            break;
    }
    EXCEPTION_ASSERT_WITH_LOG(match != 0, logicalaccess::LibLogicalAccessException,
                              "No persistent TPM key matches the configured name.");
    openKey(tpm, match);
    EXCEPTION_ASSERT_WITH_LOG(matchesName(tpm.context, tpm.key, expected),
                              logicalaccess::LibLogicalAccessException,
                              "TPM key name changed during lookup.");
}
}
#endif

namespace logicalaccess
{
TPMKeyStorage::~TPMKeyStorage()
{
    security::secureZeroBuffer(authorization_);
}

void TPMKeyStorage::setAuthorization(const ByteVector &authorization)
{
    ByteVector copy = authorization;
    security::secureZeroBuffer(authorization_);
    authorization_ = std::move(copy);
}

bool TPMKeyStorage::supportsAES() const
{
#ifdef LLA_BUILD_TPM
    return true;
#else
    return false;
#endif
}

ByteVector TPMKeyStorage::aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                     std::shared_ptr<Key> key)
{
    return aesCrypt(data, iv, key, true);
}

ByteVector TPMKeyStorage::aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                     std::shared_ptr<Key> key)
{
    return aesCrypt(data, iv, key, false);
}

ByteVector TPMKeyStorage::aesCrypt(const ByteVector &data, const ByteVector &iv,
                                   const std::shared_ptr<Key> &key, bool encrypt)
{
#ifndef LLA_BUILD_TPM
    (void)data;
    (void)iv;
    (void)key;
    (void)encrypt;
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "TPM support is not enabled in this build.");
#else
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage().get() == this &&
                              (key->getLength() == 16 || key->getLength() == 32) &&
                              iv.size() == 16 && data.size() % 16 == 0,
                              LibLogicalAccessException, "Invalid TPM AES key, IV or data length.");
    EXCEPTION_ASSERT_WITH_LOG((handle_ != 0 || !objectName_.empty()) &&
                              (handle_ == 0 ||
                               (handle_ >= TPM2_PERSISTENT_FIRST && handle_ <= TPM2_PERSISTENT_LAST)) &&
                              objectName_.size() <= sizeof(TPM2B_NAME{}.name),
                              LibLogicalAccessException, "A valid persistent TPM handle or object name is required.");
    AuthGuard auth;
    EXCEPTION_ASSERT_WITH_LOG(!authorization_.empty() &&
                              authorization_.size() <= sizeof(auth.value.buffer),
                              LibLogicalAccessException, "A nonempty TPM key authorization is required.");
    if (data.empty())
        return {};

    auth.value.size = static_cast<UINT16>(authorization_.size());
    std::copy(authorization_.begin(), authorization_.end(), auth.value.buffer);

    TpmContext tpm;
    checkTpm(Tss2_TctiLdr_Initialize("tbs", &tpm.transport), "Initializing TPM TBS transport");
    checkTpm(Esys_Initialize(&tpm.context, tpm.transport, nullptr), "Initializing TPM ESAPI");
    if (handle_ != 0)
    {
        openKey(tpm, handle_);
        EXCEPTION_ASSERT_WITH_LOG(objectName_.empty() ||
                                  matchesName(tpm.context, tpm.key, objectName_),
                                  LibLogicalAccessException,
                                  "TPM key name does not match the configured name.");
    }
    else
    {
        findKeyByName(tpm, objectName_);
    }

    TPM2B_PUBLIC *rawPublic = nullptr;
    checkTpm(Esys_ReadPublic(tpm.context, tpm.key, ESYS_TR_NONE, ESYS_TR_NONE,
                             ESYS_TR_NONE, &rawPublic, nullptr, nullptr), "Reading TPM key properties");
    std::unique_ptr<TPM2B_PUBLIC, EsysDeleter<TPM2B_PUBLIC>> publicKey(rawPublic);
    EXCEPTION_ASSERT_WITH_LOG(publicKey && publicKey->publicArea.type == TPM2_ALG_SYMCIPHER,
                              LibLogicalAccessException, "TPM key is not a symmetric cipher key.");
    const auto &area = publicKey->publicArea;
    const auto &symmetric = area.parameters.symDetail.sym;
    const auto required = encrypt ? TPMA_OBJECT_SIGN_ENCRYPT : TPMA_OBJECT_DECRYPT;
    EXCEPTION_ASSERT_WITH_LOG(symmetric.algorithm == TPM2_ALG_AES &&
                              symmetric.keyBits.aes == key->getLength() * 8 &&
                              (symmetric.mode.aes == TPM2_ALG_NULL || symmetric.mode.aes == TPM2_ALG_CBC) &&
                              (area.objectAttributes & required) != 0 &&
                              (area.objectAttributes & TPMA_OBJECT_RESTRICTED) == 0 &&
                              (area.objectAttributes & TPMA_OBJECT_USERWITHAUTH) != 0,
                              LibLogicalAccessException, "TPM key does not permit the requested AES-CBC operation.");

    checkTpm(Esys_TR_SetAuth(tpm.context, tpm.key, &auth.value), "Setting TPM key authorization");
    TPMT_SYM_DEF sessionCipher{};
    sessionCipher.algorithm = TPM2_ALG_AES;
    sessionCipher.keyBits.aes = 128;
    sessionCipher.mode.aes = TPM2_ALG_CFB;
    checkTpm(Esys_StartAuthSession(tpm.context, ESYS_TR_NONE, tpm.key, ESYS_TR_NONE,
                                   ESYS_TR_NONE, ESYS_TR_NONE, nullptr, TPM2_SE_HMAC,
                                   &sessionCipher, TPM2_ALG_SHA256, &tpm.session),
             "Starting TPM authorization session");
    const TPMA_SESSION flags = TPMA_SESSION_CONTINUESESSION | TPMA_SESSION_DECRYPT |
                               TPMA_SESSION_ENCRYPT;
    checkTpm(Esys_TRSess_SetAttributes(tpm.context, tpm.session, flags, flags),
             "Configuring TPM authorization session");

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
        const auto rc = Esys_EncryptDecrypt2(tpm.context, tpm.key, tpm.session,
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
#endif
}

void TPMKeyStorage::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    if (handle_ != 0)
        node.put("Handle", handle_);
    if (!objectName_.empty())
        node.put("ObjectName", BufferHelper::getHex(objectName_));
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void TPMKeyStorage::unSerialize(boost::property_tree::ptree &node)
{
    const auto handle = node.get_child_optional("Handle");
    const auto name = node.get_child_optional("ObjectName");
    handle_ = handle ? handle->get_value<uint32_t>() : 0;
    objectName_ = name ? BufferHelper::fromHexString(name->get_value<std::string>()) : ByteVector();
    security::secureZeroBuffer(authorization_);
    authorization_.clear();
}
}

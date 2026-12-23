/**
 * Tests of TPMConnection against a simulated TPM library, defined below.
 */

#define LLA_BUILD_TPM
#include "tpmconnection.cpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <thread>

using namespace logicalaccess;

namespace
{
const ByteVector GOOD_AUTHORIZATION = {0x12, 0x34};
const ByteVector KEY_NAME           = {0x00, 0x0b, 0x01};
constexpr TPM2_HANDLE KEY_HANDLE    = TPM2_PERSISTENT_FIRST + 7;

struct FakeTPM
{
    int transports = 0, openTransports = 0, openContexts = 0;
    int keyLookups = 0, sessions = 0, openSessions = 0, operations = 0, clearedAuths = 0;
    bool authorized = false;
    std::atomic<int> concurrent{0};
    bool overlapped = false;
    // Error of the next operations.
    TSS2_RC error     = TSS2_RC_SUCCESS;
    int errorCount    = 0;
    TSS2_RC openError = TSS2_RC_SUCCESS;
};
FakeTPM *tpm = nullptr;

template <typename T> T *allocate()
{
    return static_cast<T *>(std::calloc(1, sizeof(T)));
}
}

extern "C" {
TSS2_RC Tss2_TctiLdr_Initialize(const char *, TSS2_TCTI_CONTEXT **context)
{
    if (tpm->openError != TSS2_RC_SUCCESS)
        return tpm->openError;
    ++tpm->transports;
    ++tpm->openTransports;
    *context = reinterpret_cast<TSS2_TCTI_CONTEXT *>(tpm);
    return TSS2_RC_SUCCESS;
}
void Tss2_TctiLdr_Finalize(TSS2_TCTI_CONTEXT **context)
{
    --tpm->openTransports;
    *context = nullptr;
}
TSS2_RC Esys_Initialize(ESYS_CONTEXT **context, TSS2_TCTI_CONTEXT *, TSS2_ABI_VERSION *)
{
    ++tpm->openContexts;
    *context = reinterpret_cast<ESYS_CONTEXT *>(tpm);
    return TSS2_RC_SUCCESS;
}
void Esys_Finalize(ESYS_CONTEXT **context)
{
    --tpm->openContexts;
    *context = nullptr;
}
void Esys_Free(void *pointer) { std::free(pointer); }
TSS2_RC Esys_TR_FromTPMPublic(ESYS_CONTEXT *, TPM2_HANDLE handle, ESYS_TR, ESYS_TR, ESYS_TR,
                              ESYS_TR *object)
{
    ++tpm->keyLookups;
    *object = handle;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_TR_GetName(ESYS_CONTEXT *, ESYS_TR handle, TPM2B_NAME **name)
{
    *name           = allocate<TPM2B_NAME>();
    (*name)->size = static_cast<UINT16>(KEY_NAME.size());
    std::copy(KEY_NAME.begin(), KEY_NAME.end(), (*name)->name);
    if (handle != KEY_HANDLE)
        (*name)->name[2] = 0xFF;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_TR_Close(ESYS_CONTEXT *, ESYS_TR *handle)
{
    *handle = ESYS_TR_NONE;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_TR_SetAuth(ESYS_CONTEXT *, ESYS_TR, TPM2B_AUTH const *auth)
{
    if (auth->size == 0)
        ++tpm->clearedAuths;
    tpm->authorized =
        ByteVector(auth->buffer, auth->buffer + auth->size) == GOOD_AUTHORIZATION;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_GetCapability(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, TPM2_CAP, UINT32, UINT32,
                           TPMI_YES_NO *more, TPMS_CAPABILITY_DATA **data)
{
    *more                         = TPM2_NO;
    *data                         = allocate<TPMS_CAPABILITY_DATA>();
    (*data)->capability           = TPM2_CAP_HANDLES;
    auto &handles                 = (*data)->data.handles;
    handles.count                 = 2;
    handles.handle[0]             = KEY_HANDLE - 1;
    handles.handle[1]             = KEY_HANDLE;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_ReadPublic(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR,
                        TPM2B_PUBLIC **result, TPM2B_NAME **, TPM2B_NAME **)
{
    *result    = allocate<TPM2B_PUBLIC>();
    auto &area = (*result)->publicArea;
    area.type  = TPM2_ALG_SYMCIPHER;
    area.objectAttributes =
        TPMA_OBJECT_SIGN_ENCRYPT | TPMA_OBJECT_DECRYPT | TPMA_OBJECT_USERWITHAUTH;
    auto &symmetric       = area.parameters.symDetail.sym;
    symmetric.algorithm   = TPM2_ALG_AES;
    symmetric.keyBits.aes = 128;
    symmetric.mode.aes    = TPM2_ALG_CBC;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_StartAuthSession(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR,
                              const TPM2B_NONCE *, TPM2_SE, const TPMT_SYM_DEF *, TPMI_ALG_HASH,
                              ESYS_TR *session)
{
    if (++tpm->concurrent != 1)
        tpm->overlapped = true;
    ++tpm->sessions;
    ++tpm->openSessions;
    *session = 1;
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_TRSess_SetAttributes(ESYS_CONTEXT *, ESYS_TR, TPMA_SESSION, TPMA_SESSION)
{
    return TSS2_RC_SUCCESS;
}
TSS2_RC Esys_FlushContext(ESYS_CONTEXT *, ESYS_TR)
{
    --tpm->concurrent;
    --tpm->openSessions;
    return TSS2_RC_SUCCESS;
}
/// XOR with the IV. The next IV is the input.
TSS2_RC Esys_EncryptDecrypt2(ESYS_CONTEXT *, ESYS_TR, ESYS_TR, ESYS_TR, ESYS_TR,
                             const TPM2B_MAX_BUFFER *input, TPMI_YES_NO, TPMI_ALG_CIPHER_MODE,
                             const TPM2B_IV *iv, TPM2B_MAX_BUFFER **output, TPM2B_IV **nextIv)
{
    ++tpm->operations;
    if (tpm->errorCount > 0)
    {
        --tpm->errorCount;
        return tpm->error;
    }
    if (!tpm->authorized)
        return TPM2_RC_AUTH_FAIL | TPM2_RC_S | TPM2_RC_1;
    *output         = allocate<TPM2B_MAX_BUFFER>();
    *nextIv         = allocate<TPM2B_IV>();
    (*output)->size = input->size;
    (*nextIv)->size = 16;
    for (int i = 0; i < 16; ++i)
    {
        (*output)->buffer[i] = input->buffer[i] ^ iv->buffer[i];
        (*nextIv)->buffer[i] = input->buffer[i];
    }
    return TSS2_RC_SUCCESS;
}
}

namespace
{
class TPMConnectionTest : public ::testing::Test
{
  protected:
    void SetUp() override { tpm = &fake; }
    void TearDown() override
    {
        connection.reset();
        EXPECT_EQ(0, fake.openTransports);
        EXPECT_EQ(0, fake.openContexts);
        EXPECT_EQ(0, fake.openSessions);
        tpm = nullptr;
    }

    ByteVector run(const ByteVector &authorization = GOOD_AUTHORIZATION,
                   const TPMConnection::KeyReference &key = {KEY_HANDLE, KEY_NAME})
    {
        return connection->aesCrypt(key, authorization, 16, ByteVector(16, 0x42),
                                    ByteVector(16, 0x01), true);
    }

    void failNext(TSS2_RC error, int count = 1)
    {
        fake.error      = error;
        fake.errorCount = count;
    }

    const ByteVector expected = ByteVector(16, 0x43);
    FakeTPM fake;
    std::unique_ptr<TPMConnection> connection{new TPMConnection};
};
}

TEST_F(TPMConnectionTest, OperationsShareTheConnectionAndTheKey)
{
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(expected, run());
    EXPECT_TRUE(connection->isOpen());
    EXPECT_EQ(1, fake.transports);
    EXPECT_EQ(1, fake.keyLookups);
    EXPECT_EQ(3, fake.sessions);
    EXPECT_EQ(3, fake.clearedAuths) << "The authorization must not stay in the TPM library";

    connection->close();
    EXPECT_FALSE(connection->isOpen());
    EXPECT_EQ(0, fake.openContexts);
    EXPECT_EQ(expected, run());
    EXPECT_EQ(2, fake.transports);
}

TEST_F(TPMConnectionTest, SearchByNameIsDoneOnce)
{
    EXPECT_EQ(expected, run(GOOD_AUTHORIZATION, {0, KEY_NAME}));
    const int lookups = fake.keyLookups;
    EXPECT_EQ(expected, run(GOOD_AUTHORIZATION, {0, KEY_NAME}));
    EXPECT_EQ(lookups, fake.keyLookups);
    EXPECT_THROW(run(GOOD_AUTHORIZATION, {0, {0x00, 0x0b, 0x02}}), LibLogicalAccessException);
    EXPECT_THROW(run(GOOD_AUTHORIZATION, {KEY_HANDLE - 1, KEY_NAME}), LibLogicalAccessException);
}

TEST_F(TPMConnectionTest, LostConnectionIsRestoredOnce)
{
    for (const TSS2_RC error :
         {TSS2_RC(TSS2_TCTI_RC_IO_ERROR), TSS2_RC(TPM2_RC_HANDLE | TPM2_RC_H | TPM2_RC_1)})
    {
        run();
        const int transports = fake.transports;
        failNext(error);
        EXPECT_EQ(expected, run());
        EXPECT_EQ(transports + 1, fake.transports);

        failNext(error, 2);
        EXPECT_THROW(run(), LibLogicalAccessException);
        EXPECT_FALSE(connection->isOpen());
    }
}

TEST_F(TPMConnectionTest, OtherErrorsAreNotRetried)
{
    run();
    const int operations = fake.operations;
    failNext(TPM2_RC_LOCKOUT);
    EXPECT_THROW(run(), LibLogicalAccessException);
    EXPECT_EQ(operations + 1, fake.operations);
    EXPECT_EQ(expected, run());
}

TEST_F(TPMConnectionTest, RejectedAuthorizationIsOnlyTriedOnce)
{
    for (int i = 0; i < 3; ++i)
        EXPECT_THROW(run({0x66}), LibLogicalAccessException);
    EXPECT_EQ(1, fake.operations);
    EXPECT_EQ(expected, run()) << "Another authorization can be used";

    connection->close();
    EXPECT_THROW(run({0x66}), LibLogicalAccessException);
    EXPECT_EQ(3, fake.operations);
}

TEST_F(TPMConnectionTest, FailedOpeningCanBeRetried)
{
    fake.openError = TSS2_TCTI_RC_IO_ERROR;
    EXPECT_THROW(connection->open(), LibLogicalAccessException);
    EXPECT_THROW(run(), LibLogicalAccessException);
    EXPECT_FALSE(connection->isOpen());
    fake.openError = TSS2_RC_SUCCESS;
    EXPECT_EQ(expected, run());
}

TEST_F(TPMConnectionTest, InvalidParametersAreRejectedBeforeConnecting)
{
    const ByteVector block(16), iv(16);
    const TPMConnection::KeyReference key{KEY_HANDLE, {}};
    EXPECT_THROW(connection->aesCrypt(key, {}, 16, block, iv, true), LibLogicalAccessException);
    EXPECT_THROW(connection->aesCrypt(key, {1}, 24, block, iv, true), LibLogicalAccessException);
    EXPECT_THROW(connection->aesCrypt(key, {1}, 16, ByteVector(15), iv, true), LibLogicalAccessException);
    EXPECT_THROW(connection->aesCrypt({0, {}}, {1}, 16, block, iv, true), LibLogicalAccessException);
    EXPECT_EQ(0, fake.transports);
    // The key of the TPM has 128 bits.
    EXPECT_THROW(connection->aesCrypt(key, GOOD_AUTHORIZATION, 32, block, iv, true), LibLogicalAccessException);
}

TEST_F(TPMConnectionTest, ConcurrentOperationsWaitForEachOther)
{
    std::atomic<int> failures(0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 200; ++i)
            {
                try
                {
                    if (run() != expected)
                        ++failures;
                    if (t == 0 && i % 20 == 0)
                        connection->close();
                }
                catch (const std::exception &)
                {
                    ++failures;
                }
            }
        });
    }
    for (auto &thread : threads)
        thread.join();
    EXPECT_EQ(0, failures);
    EXPECT_FALSE(fake.overlapped);
}

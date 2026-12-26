/**
 * Tests of the PKCS plugin, reached through PKCSKeyStorage and PKCSKeyStorageContext, against
 * the fakepkcs11 library.
 */

#include "fakepkcs11.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/cards/pkcskeystorage.hpp>
#include <logicalaccess/cards/pkcskeystoragecontext.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/services/ecdsa_crypto_service.hpp>
#include <logicalaccess/services/pkcs_connection.hpp>

#include <boost/property_tree/ptree.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace logicalaccess;

namespace
{
// See fakepkcs11.cpp.
constexpr size_t STANDARD_SLOT     = 0;
constexpr size_t STICKY_LOGIN_SLOT = 1;

// From the PKCS#11 specification.
constexpr unsigned long CKA_LABEL     = 0x003;
constexpr unsigned long CKA_VALUE     = 0x011;
constexpr unsigned long CKA_ID        = 0x102;
constexpr unsigned long CKA_VALUE_LEN = 0x161;

std::shared_ptr<PKCSKeyStorageContext> makeContext(size_t slot                 = STANDARD_SLOT,
                                                   const std::string &password = "1234",
                                                   const std::string &name     = "hsm")
{
    auto context = std::make_shared<PKCSKeyStorageContext>(name);
    context->setLibraryPath(LLA_FAKE_PKCS11_LIBRARY);
    context->setSlotId(slot);
    context->setPassword(password);
    return context;
}

template <typename KeyT = AES128Key>
std::shared_ptr<KeyT> makeUnboundKey(const ByteVector &id           = {0x01, 0x02},
                                     const std::string &contextName = "hsm")
{
    auto storage = std::make_shared<PKCSKeyStorage>();
    storage->set_context_name(contextName);
    storage->set_key_id(id);
    auto key = std::make_shared<KeyT>();
    key->setKeyStorage(storage);
    return key;
}

template <typename KeyT = AES128Key>
std::shared_ptr<KeyT> makeKey(const std::shared_ptr<PKCSKeyStorageContext> &context,
                              const ByteVector &id = {0x01, 0x02})
{
    auto contexts = std::make_shared<KeyStorageContextRegistry>();
    contexts->add(context);
    return bindKeyStorage(makeUnboundKey<KeyT>(id, context->getName()),
                          std::shared_ptr<KeyStorageContextProvider>(contexts));
}

boost::property_tree::ptree save(const std::shared_ptr<PKCSKeyStorageContext> &context)
{
    boost::property_tree::ptree node;
    context->serialize(node);
    return node.get_child("PKCSKeyStorageContext");
}

std::shared_ptr<PKCSKeyStorageContext> load(boost::property_tree::ptree node)
{
    auto context = std::make_shared<PKCSKeyStorageContext>();
    context->unSerialize(node);
    return context;
}

class test_pkcskeystorage : public ::testing::Test
{
  protected:
    static void SetUpTestCase()
    {
        // Only the PKCS plugin is needed.
        Settings::getInstance()->PluginFolders = {LLA_PKCS_PLUGIN_DIR};
    }

    void SetUp() override
    {
        fakePKCS11RemoveP256Keys();
        // The login of the sticky slot outlives the tests.
        fakePKCS11LoseSessions();
        fakePKCS11ResetCounters();
    }

    void TearDown() override
    {
        EXPECT_EQ(0, fakePKCS11Counters().openSessions) << "A session was not closed";
    }

    void expectRoundTrip(const std::shared_ptr<AES128Key> &key)
    {
        AESCryptoService service;
        EXPECT_EQ(cipher, service.aes_encrypt(plain, iv, key));
        EXPECT_EQ(plain, service.aes_decrypt(cipher, iv, key));
    }

    static void expectError(const std::string &message, const std::function<void()> &function)
    {
        try
        {
            function();
            ADD_FAILURE() << "Expected an error with: " << message;
        }
        catch (const std::exception &e)
        {
            EXPECT_NE(std::string::npos, std::string(e.what()).find(message)) << e.what();
        }
    }

    const ByteVector plain  = ByteVector(32, 0x42);
    const ByteVector iv     = ByteVector(16, 0x17);
    const ByteVector cipher = ByteVector(32, 0x42 ^ 0x17);
};
}

TEST_F(test_pkcskeystorage, operations_share_one_session)
{
    for (const auto slot : {STANDARD_SLOT, STICKY_LOGIN_SLOT})
    {
        fakePKCS11ResetCounters();
        const auto key = makeKey(makeContext(slot));
        for (int i = 0; i < 3; ++i)
            expectRoundTrip(key);

        const auto counters = fakePKCS11Counters();
        EXPECT_EQ(1, counters.sessionsOpened);
        EXPECT_EQ(1, counters.loginAttempts);
        EXPECT_EQ(1, counters.keySearches);
    }
}

TEST_F(test_pkcskeystorage, triple_des)
{
    const auto key     = makeKey(makeContext());
    const auto storage = key->getKeyStorage();
    EXPECT_TRUE(storage->supportsTripleDES());
    const ByteVector desIv(8, 0x17);
    const auto encrypted = storage->tripleDESEncrypt(plain, desIv, key);
    EXPECT_NE(plain, encrypted);
    EXPECT_EQ(plain, storage->tripleDESDecrypt(encrypted, desIv, key));
    EXPECT_EQ(1, fakePKCS11Counters().sessionsOpened);

    EXPECT_THROW(storage->tripleDESEncrypt(plain, iv, key), LibLogicalAccessException);
}

TEST_F(test_pkcskeystorage, ecdsa)
{
    const ByteVector privateKey(32, 0x42);
    const auto publicKey = p256::getPublicKey(privateKey);
    fakePKCS11AddP256Keys(publicKey, privateKey);
    const auto context = makeContext();
    const auto key     = makeKey<P256Key>(context);
    EXPECT_TRUE(key->getKeyStorage()->supportsECDSA());

    ECDSACryptoService service;
    const auto isSigned = [&](const std::shared_ptr<P256Key> &signingKey) {
        return p256::verify(publicKey, openssl::SHA256Hash(plain),
                            service.sign(plain, signingKey));
    };
    EXPECT_EQ(publicKey, service.getPublicKey(key));
    EXPECT_TRUE(isSigned(key));
    // An AES key has the same identity.
    expectRoundTrip(makeKey(context));
    EXPECT_TRUE(isSigned(key));
    EXPECT_EQ(1, fakePKCS11Counters().sessionsOpened);

    fakePKCS11LoseSessions();
    EXPECT_TRUE(isSigned(key));
    fakePKCS11LoseLogin();
    EXPECT_TRUE(isSigned(key));

    EXPECT_TRUE(isSigned(makeKey<P256Key>(context, {0x03})));

    const auto withoutPublicKey = makeKey<P256Key>(context, {0x04});
    expectError("doesn't have the public key", [&] { service.sign(plain, withoutPublicKey); });
    withoutPublicKey->setPublicKey(publicKey);
    EXPECT_TRUE(isSigned(withoutPublicKey));

    const auto mismatch = makeKey<P256Key>(context, {0x05});
    expectError("expected key", [&] { service.sign(plain, mismatch); });
    const auto unknown = makeKey<P256Key>(context, {0x06});
    expectError("No PKCS#11 object", [&] { service.sign(plain, unknown); });
}

TEST_F(test_pkcskeystorage, login_that_outlives_the_sessions_is_accepted)
{
    for (int i = 0; i < 2; ++i)
        expectRoundTrip(makeKey(makeContext(STICKY_LOGIN_SLOT)));
    EXPECT_EQ(2, fakePKCS11Counters().sessionsOpened);
    EXPECT_EQ(1, fakePKCS11Counters().loginAttempts);
}

TEST_F(test_pkcskeystorage, concurrent_operations)
{
    const auto context = makeContext();
    const auto key     = makeKey(context);
    std::atomic<int> failures(0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back([this, &failures, &key] {
            try
            {
                AESCryptoService service;
                for (int i = 0; i < 200; ++i)
                {
                    if (service.aes_encrypt(plain, iv, key) != cipher)
                        ++failures;
                }
            }
            catch (const std::exception &)
            {
                ++failures;
            }
        });
    }
    for (auto &thread : threads)
        thread.join();
    EXPECT_EQ(0, failures);
    EXPECT_EQ(1, fakePKCS11Counters().loginAttempts);
    EXPECT_LE(fakePKCS11Counters().openSessions, 4) << "Too many idle sessions are kept";
}

TEST_F(test_pkcskeystorage, equal_contexts_share_sessions_until_the_last_one_is_closed)
{
    const auto first  = makeContext();
    const auto second = makeContext();
    first->open();
    second->open();
    EXPECT_TRUE(first->isOpen());
    EXPECT_TRUE(second->isOpen());
    EXPECT_EQ(1, fakePKCS11Counters().openSessions);

    first->close();
    EXPECT_FALSE(first->isOpen());
    EXPECT_EQ(1, fakePKCS11Counters().openSessions);
    expectRoundTrip(makeKey(second));

    second->close();
    EXPECT_EQ(0, fakePKCS11Counters().openSessions);
    EXPECT_EQ(1, fakePKCS11Counters().loginAttempts);
}

TEST_F(test_pkcskeystorage, closed_context_opens_again_when_used)
{
    const auto context = makeContext();
    const auto key     = makeKey(context);
    expectRoundTrip(key);
    context->close();
    expectRoundTrip(key);
    EXPECT_EQ(2, fakePKCS11Counters().loginAttempts);
}

TEST_F(test_pkcskeystorage, lost_connection_is_restored)
{
    const std::vector<std::function<void()>> incidents = {
        fakePKCS11LoseSessions, fakePKCS11LoseLogin, fakePKCS11ChangeKeyHandle};
    const auto key = makeKey(makeContext());
    expectRoundTrip(key);
    for (const auto &incident : incidents)
    {
        incident();
        expectRoundTrip(key);
    }
}

TEST_F(test_pkcskeystorage, lost_login_is_restored_for_a_key_not_used_yet)
{
    // The token then reports that there is no such key, instead of an error.
    const auto context = makeContext();
    context->open();
    fakePKCS11LoseLogin();
    expectRoundTrip(makeKey(context));
}

TEST_F(test_pkcskeystorage, wrong_password_is_only_tried_once)
{
    const auto context = makeContext(STANDARD_SLOT, "wrong");
    const auto key     = makeKey(context);
    expectError("CKR_PIN_INCORRECT", [&] { context->open(); });
    EXPECT_FALSE(context->isOpen());
    for (int i = 0; i < 3; ++i)
        expectError("CKR_PIN_INCORRECT", [&] { AESCryptoService().aes_encrypt(plain, iv, key); });
    EXPECT_EQ(1, fakePKCS11Counters().loginAttempts);

    context->setPassword("1234");
    expectRoundTrip(key);
}

TEST_F(test_pkcskeystorage, wrong_password_is_reported_while_the_token_is_in_use)
{
    const auto context = makeContext();
    context->open();
    expectError("another password", [] { makeContext(STANDARD_SLOT, "wrong")->open(); });
}

TEST_F(test_pkcskeystorage, unknown_key_is_reported)
{
    const auto context = makeContext();
    expectError("No PKCS#11 object matches",
                [&] { AESCryptoService().aes_encrypt(plain, iv, makeKey(context, {0x09})); });
    expectRoundTrip(makeKey(context));
}

TEST_F(test_pkcskeystorage, created_keys_can_be_used_then_deleted)
{
    const auto context    = makeContext();
    const auto connection = context->getConnection();
    const std::vector<std::function<void()>> creations = {
        [&] { connection->generateAesKey({0x05}, 32, "new"); },
        [&] { connection->importAesKey({0x05}, ByteVector(16, 0xAA), "new"); }};
    for (const auto &create : creations)
    {
        create();
        expectRoundTrip(makeKey(context, {0x05}));
        expectError("already has this identity", create);

        const auto found = connection->findObjects({{CKA_ID, {0x05}}}, {CKA_LABEL, CKA_VALUE});
        ASSERT_EQ(1u, found.size());
        // Without the value, which is secret.
        EXPECT_EQ((PKCSAttributes{{CKA_LABEL, {'n', 'e', 'w'}}}), found[0]);

        connection->deleteKey({0x05});
        EXPECT_TRUE(connection->findObjects({{CKA_ID, {0x05}}}, {}).empty());
        expectError("No PKCS#11 object matches",
                    [&] { connection->aesEncrypt(plain, iv, {0x05}); });
        expectRoundTrip(makeKey(context));
    }
}

TEST_F(test_pkcskeystorage, key_management_refuses_wrong_parameters)
{
    const auto connection = makeContext()->getConnection();
    expectError("16, 24 or 32 bytes", [&] { connection->generateAesKey({0x05}, 15, ""); });
    expectError("16, 24 or 32 bytes", [&] { connection->importAesKey({0x05}, {}, ""); });
    expectError("needs an identity", [&] { connection->generateAesKey({}, 16, ""); });
    expectError("needs an identity", [&] { connection->deleteKey({}); });
    expectError("already has this identity",
                [&] { connection->generateAesKey({0x01, 0x02}, 16, ""); });
    expectError("No PKCS#11 secret key", [&] { connection->deleteKey({0x05}); });
    EXPECT_EQ(1u, connection->findObjects({}, {}).size());
}

TEST_F(test_pkcskeystorage, all_the_objects_are_found)
{
    const auto connection = makeContext()->getConnection();
    for (uint8_t i = 0; i < 70; ++i)
        connection->generateAesKey({0x07, i}, 16, "many");
    EXPECT_EQ(71u, connection->findObjects({}, {CKA_ID}).size());
    EXPECT_EQ(70u, connection->findObjects({{CKA_LABEL, {'m', 'a', 'n', 'y'}}}, {}).size());
    const auto last = connection->findObjects({{CKA_ID, {0x07, 69}}}, {CKA_VALUE_LEN});
    ASSERT_EQ(1u, last.size());
    EXPECT_EQ(sizeof(unsigned long), last[0].at(CKA_VALUE_LEN).size());
    for (uint8_t i = 0; i < 70; ++i)
        connection->deleteKey({0x07, i});
    EXPECT_EQ(1u, connection->findObjects({}, {}).size());
}

TEST_F(test_pkcskeystorage, slots_are_listed_without_login)
{
    // Even if the token is in use with another password.
    const auto context = makeContext();
    context->open();
    fakePKCS11ResetCounters();
    const auto slots = makeContext(STANDARD_SLOT, "wrong")->getConnection()->getSlots();
    ASSERT_EQ(3u, slots.size());
    EXPECT_EQ(1u, slots[1].id);
    EXPECT_EQ("Fake slot 1", slots[1].description);
    EXPECT_TRUE(slots[1].hasToken);
    EXPECT_EQ(std::string(32, 'L'), slots[1].tokenLabel);
    EXPECT_EQ("Fake token", slots[1].tokenModel);
    EXPECT_EQ("123", slots[1].tokenSerialNumber);
    EXPECT_FALSE(slots[2].hasToken);
    EXPECT_EQ(0, fakePKCS11Counters().loginAttempts);
}

TEST_F(test_pkcskeystorage, logout_ends_a_login_that_outlives_the_sessions)
{
    const auto context = makeContext(STICKY_LOGIN_SLOT);
    expectRoundTrip(makeKey(context));
    context->getConnection()->logout();
    EXPECT_FALSE(context->isOpen());
    EXPECT_EQ(0, fakePKCS11Counters().openSessions);
    context->getConnection()->logout(); // Not logged in anymore.
    expectRoundTrip(makeKey(context));
    EXPECT_EQ(2, fakePKCS11Counters().loginAttempts);
}

TEST_F(test_pkcskeystorage, two_libraries_at_once)
{
    const auto other = makeContext();
    other->setLibraryPath(LLA_OTHER_FAKE_PKCS11_LIBRARY);
    const auto key      = makeKey(makeContext());
    const auto otherKey = makeKey(other);
    expectRoundTrip(key);
    EXPECT_EQ(ByteVector(32, 0x42 ^ 0x17 ^ 0xFF),
              AESCryptoService().aes_encrypt(plain, iv, otherKey));
    expectRoundTrip(key);
}

TEST_F(test_pkcskeystorage, same_library_with_another_path)
{
    std::string path = LLA_FAKE_PKCS11_LIBRARY;
    path.insert(path.find_last_of("/\\") + 1, "./");
    const auto other = makeContext();
    other->setLibraryPath(path);
    const auto context = makeContext();
    context->open();
    other->open();
    expectRoundTrip(makeKey(other));
    EXPECT_EQ(1, fakePKCS11Counters().openSessions);
    EXPECT_EQ(1, fakePKCS11Counters().loginAttempts);
}

TEST_F(test_pkcskeystorage, other_kind_of_library_is_refused)
{
    const auto context = makeContext();
    context->setLibraryPath(LLA_NOT_PKCS11_LIBRARY);
    expectError("Not a PKCS#11 library", [&] { context->open(); });
}

TEST_F(test_pkcskeystorage, conflicting_properties_are_reported)
{
    makeContext()->open(); // Without properties.
    auto context = makeContext();
    context->setProperties({{"LLA_TEST_PKCS_PROPERTY", "a"}});
    expectError("other properties", [&] { context->open(); });
}

TEST_F(test_pkcskeystorage, missing_library_is_reported_then_retried)
{
    const auto context = makeContext();
    const auto key     = makeKey(context);
    context->setLibraryPath("missing-library");
    EXPECT_THROW(context->open(), std::exception);
    context->setLibraryPath(LLA_FAKE_PKCS11_LIBRARY);
    expectRoundTrip(key);
}

TEST_F(test_pkcskeystorage, unbound_storage_is_reported)
{
    expectError("must be bound to its context 'hsm'",
                [&] { AESCryptoService().aes_encrypt(plain, iv, makeUnboundKey()); });
}

TEST_F(test_pkcskeystorage, saved_context_works_out_of_the_box)
{
    const auto context = makeContext();
    context->setProperties({{"SOME(NAME).WITH", "a value"}});
    const auto loaded = load(save(context));
    EXPECT_EQ("hsm", loaded->getName());
    EXPECT_EQ(context->getProperties(), loaded->getProperties());
    EXPECT_FALSE(loaded->isRuntimePasswordRequired());

    expectRoundTrip(makeKey(load(save(makeContext()))));
}

TEST_F(test_pkcskeystorage, runtime_password_is_never_saved)
{
    const auto context = makeContext(STANDARD_SLOT, "");
    context->setRuntimePassword("1234");
    const auto key = makeKey(context);
    expectRoundTrip(key);
    context->close();

    const auto saved = save(context);
    EXPECT_FALSE(saved.get_child_optional("Password"));
    const auto loaded = load(saved);
    fakePKCS11ResetCounters();
    expectError("must provide the password", [&] { loaded->open(); });
    EXPECT_EQ(0, fakePKCS11Counters().loginAttempts);
    loaded->setRuntimePassword("1234");
    expectRoundTrip(makeKey(loaded));
}

TEST_F(test_pkcskeystorage, runtime_password_overrides_the_saved_one)
{
    const auto context = makeContext(STANDARD_SLOT, "wrong");
    context->setRuntimePassword("1234");
    expectRoundTrip(makeKey(context));
    EXPECT_EQ("wrong", save(context).get<std::string>("Password"));
}

TEST_F(test_pkcskeystorage, required_runtime_password_clears_the_saved_one)
{
    const auto context = makeContext();
    context->requireRuntimePassword();
    const auto saved = save(context);
    EXPECT_FALSE(saved.get_child_optional("Password"));
    EXPECT_TRUE(load(saved)->isRuntimePasswordRequired());
}

TEST_F(test_pkcskeystorage, saved_key)
{
    PKCSKeyStorage storage;
    storage.set_key_id({0x01, 0x02});
    storage.set_context_name("hsm");
    boost::property_tree::ptree tree;
    storage.serialize(tree);

    PKCSKeyStorage loaded;
    loaded.unSerialize(tree.get_child("PKCSStorage"));
    EXPECT_EQ(storage.get_key_id(), loaded.get_key_id());
    EXPECT_EQ("hsm", loaded.getContextName());
    EXPECT_TRUE(loaded.needsContext());
}

TEST_F(test_pkcskeystorage, key_saved_by_an_older_version_is_refused)
{
    boost::property_tree::ptree node;
    node.put("KeyIdentity", "0102");
    node.put("SlotId", 0);
    node.put("PKCSLibraryPath", LLA_FAKE_PKCS11_LIBRARY);
    node.put("PKCSPassword", "1234");
    expectError("older version", [&] { PKCSKeyStorage().unSerialize(node); });
}

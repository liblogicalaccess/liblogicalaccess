/**
 * Tests of the key storage contexts: how they are found, saved, and used by the readers and
 * the DESFire commands. See test_pkcskeystorage.cpp for the use of a PKCS#11 library.
 */

#include <gtest/gtest.h>

#include "desfire_test_cards.hpp"

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/cards/pkcskeystorage.hpp>
#include <logicalaccess/cards/pkcskeystoragecontext.hpp>
#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/cards/tpmkeystoragecontext.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunitconfiguration.hpp>

#include <boost/property_tree/ptree.hpp>

#include <functional>
#include <string>

using namespace logicalaccess;

namespace
{
/// Gives PKCS#11 keys a storage that computes with a known secret.
class FakeContext : public KeyStorageContext
{
  public:
    explicit FakeContext(const std::string &name, ByteVector secret = ByteVector(16, 0x33))
        : KeyStorageContext(name)
        , secret_(std::move(secret))
    {
    }

    KeyStorageType getType() const override { return KST_PKCS; }
    std::string getDefaultXmlNodeName() const override { return "FakeContext"; }
    void open() override
    {
        ++openings;
        if (failing)
            throw std::runtime_error("Cannot open");
        opened = true;
    }
    void close() override { opened = false; }
    bool isOpen() const override { return opened; }
    std::shared_ptr<KeyStorage> bind(const std::shared_ptr<Key> &) override
    {
        ++bindings;
        return std::make_shared<ExternalAESStorage>(secret_);
    }

    int openings = 0;
    int bindings = 0;
    bool opened  = false;
    bool failing = false;

  protected:
    void serializeSettings(boost::property_tree::ptree &) override {}
    void unSerializeSettings(boost::property_tree::ptree &) override {}

  private:
    ByteVector secret_;
};

std::shared_ptr<DESFireKey> makeStoredKey(const std::string &contextName)
{
    auto storage = std::make_shared<PKCSKeyStorage>();
    storage->set_context_name(contextName);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    return key;
}

std::shared_ptr<DESFireKey> makeMemoryKey(const ByteVector &data)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setData(data);
    return key;
}

std::shared_ptr<KeyStorageContextRegistry>
makeRegistry(std::vector<std::shared_ptr<KeyStorageContext>> contexts)
{
    auto registry = std::make_shared<KeyStorageContextRegistry>();
    for (const auto &context : contexts)
        registry->add(context);
    return registry;
}

void expectError(const std::string &message, const std::function<void()> &function)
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

/// Also accepts a ChangeKey command, and keeps its data.
class ChangeKeyCard : public EV1NativeCard
{
  public:
    using EV1NativeCard::EV1NativeCard;
    ByteVector changeKeyData;

  protected:
    ISO7816Response transmit_plain(unsigned char ins, const ByteVector &data, unsigned char le,
                                   bool forceLc) override
    {
        if (ins != DF_INS_CHANGE_KEY)
            return EV1NativeCard::transmit_plain(ins, data, le, forceLc);
        changeKeyData = data;
        return ISO7816Response({}, 0x91, 0x00);
    }
};

std::shared_ptr<PCSCReaderUnit> makeReader(const std::string &name)
{
    // Readers only keep a weak reference to it.
    static const auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
    auto reader                = std::make_shared<PCSCReaderUnit>(name);
    reader->setReaderProvider(provider);
    return reader;
}
}

TEST(test_keystoragecontext, registry_finds_contexts_by_type_and_name)
{
    const auto unnamed  = std::make_shared<FakeContext>("");
    const auto named    = std::make_shared<FakeContext>("a");
    const auto registry = makeRegistry({unnamed, named});
    EXPECT_EQ(unnamed, registry->getKeyStorageContext(KST_PKCS, ""));
    EXPECT_EQ(named, registry->getKeyStorageContext(KST_PKCS, "a"));
    EXPECT_EQ(nullptr, registry->getKeyStorageContext(KST_PKCS, "b"));
    EXPECT_EQ(nullptr, registry->getKeyStorageContext(KST_SAM, "a"));

    expectError("already is", [&] { registry->add(std::make_shared<FakeContext>("a")); });
    registry->remove(named);
    EXPECT_EQ(nullptr, registry->getKeyStorageContext(KST_PKCS, "a"));
    EXPECT_THROW(registry->add(nullptr), LibLogicalAccessException);
    EXPECT_THROW(KeyStorageContext::createFromType(KST_COMPUTER_MEMORY),
                 LibLogicalAccessException);
}

TEST(test_keystoragecontext, failing_context_does_not_prevent_the_others_from_opening)
{
    const auto failing  = std::make_shared<FakeContext>("failing");
    const auto working  = std::make_shared<FakeContext>("working");
    failing->failing    = true;
    const auto registry = makeRegistry({failing, working});
    EXPECT_NO_THROW(registry->open());
    EXPECT_EQ(1, failing->openings);
    EXPECT_TRUE(working->isOpen());
    registry->close();
    EXPECT_FALSE(working->isOpen());
}

TEST(test_keystoragecontext, required_context_must_open)
{
    const auto working  = std::make_shared<FakeContext>("working");
    const auto failing  = std::make_shared<FakeContext>("failing");
    failing->failing    = true;
    failing->setRequired(true);
    const auto registry = makeRegistry({working, failing});
    expectError("Cannot open", [&] { registry->open(); });
    EXPECT_FALSE(working->isOpen());
}

TEST(test_keystoragecontext, sam_context_comes_from_its_plugin)
{
    const auto context = KeyStorageContext::createFromType(KST_SAM);
    ASSERT_TRUE(context);
    EXPECT_EQ(KST_SAM, context->getType());
    EXPECT_TRUE(context->isRequired());
}

TEST(test_keystoragecontext, binding)
{
    const std::shared_ptr<KeyStorageContextProvider> provider =
        makeRegistry({std::make_shared<FakeContext>("a")});

    const auto memoryKey = makeMemoryKey(makeKey());
    EXPECT_EQ(memoryKey, bindKeyStorage(memoryKey, provider));
    EXPECT_EQ(memoryKey, bindKeyStorage(memoryKey, {}));
    EXPECT_EQ(nullptr, bindKeyStorage(std::shared_ptr<DESFireKey>(), provider));

    const auto key     = makeStoredKey("a");
    const auto storage = key->getKeyStorage();
    const auto bound   = bindKeyStorage(key, provider);
    EXPECT_NE(key, bound);
    EXPECT_EQ(storage, key->getKeyStorage());
    EXPECT_TRUE(std::dynamic_pointer_cast<ExternalAESStorage>(bound->getKeyStorage()));

    expectError("context 'b'", [&] { bindKeyStorage(makeStoredKey("b"), provider); });
    expectError("context 'a'", [&] { bindKeyStorage(key, {}); });
}

TEST(test_keystoragecontext, readers_save_their_contexts)
{
    const auto reader  = makeReader("");
    const auto context = std::make_shared<PKCSKeyStorageContext>("hsm");
    context->setLibraryPath("library");
    context->setSlotId(3);
    context->setPassword("1234");
    reader->getConfiguration()->getKeyStorageContexts()->add(context);
    boost::property_tree::ptree tree;
    reader->serialize(tree);

    const auto restored = makeReader("");
    const auto stale    = std::make_shared<FakeContext>("stale");
    restored->getConfiguration()->getKeyStorageContexts()->add(stale);
    restored->unSerialize(tree.get_child(reader->getDefaultXmlNodeName()));
    const auto contexts = restored->getConfiguration()->getKeyStorageContexts()->getContexts();
    ASSERT_EQ(1U, contexts.size());
    const auto loaded = std::dynamic_pointer_cast<PKCSKeyStorageContext>(contexts[0]);
    ASSERT_TRUE(loaded);
    EXPECT_EQ("hsm", loaded->getName());
    EXPECT_EQ("library", loaded->getLibraryPath());
    EXPECT_EQ(3U, loaded->getSlotId());
    EXPECT_EQ("1234", loaded->getPassword());
}

TEST(test_keystoragecontext, reader_saved_without_contexts)
{
    const auto reader = makeReader("");
    boost::property_tree::ptree tree;
    reader->serialize(tree);
    auto node = tree.get_child(reader->getDefaultXmlNodeName());
    EXPECT_FALSE(node.get_child_optional("KeyStorageContexts"));

    reader->getConfiguration()->getKeyStorageContexts()->add(std::make_shared<FakeContext>("a"));
    reader->unSerialize(node);
    EXPECT_TRUE(reader->getConfiguration()->getKeyStorageContexts()->getContexts().empty());
}

TEST(test_keystoragecontext, reader_opens_and_closes_its_contexts)
{
    const auto reader  = makeReader("");
    const auto context = std::make_shared<FakeContext>("a");
    reader->getConfiguration()->getKeyStorageContexts()->add(context);
    // The PC/SC implementation needs a reader.
    ASSERT_TRUE(reader->ISO7816ReaderUnit::connectToReader());
    EXPECT_TRUE(context->isOpen());
    reader->ISO7816ReaderUnit::disconnectFromReader();
    EXPECT_FALSE(context->isOpen());
}

TEST(test_keystoragecontext, chips_get_the_contexts_of_their_reader)
{
    // Each name selects a type of PC/SC proxy, with its own type of configuration.
    for (const std::string name :
         {"Plain test reader", "OMNIKEY CardMan 5x21-CL 0", "OMNIKEY 5022 0",
          "SpringCard test 0", "ACS ACR122 0", "ACS ACR1222 3S PICC Reader PICC 0"})
    {
        SCOPED_TRACE(name);
        // The contexts are added before or after the proxy is created.
        for (const bool before : {true, false})
        {
            const auto context = std::make_shared<FakeContext>("a");
            const auto reader  = makeReader("");
            if (before)
                reader->getConfiguration()->getKeyStorageContexts()->add(context);
            reader->setName(name);
            if (!before)
                reader->getConfiguration()->getKeyStorageContexts()->add(context);
            const auto provider = reader->createChip("DESFireEV2")->getKeyStorageContextProvider();
            ASSERT_TRUE(provider);
            EXPECT_EQ(context, provider->getKeyStorageContext(KST_PKCS, "a"));
        }

        const auto context       = std::make_shared<FakeContext>("a");
        const auto configuration = std::make_shared<PCSCReaderUnitConfiguration>();
        configuration->getKeyStorageContexts()->add(context);
        const auto reader = makeReader("");
        reader->setName(name);
        reader->setConfiguration(configuration);
        const auto provider = reader->createChip("DESFireEV2")->getKeyStorageContextProvider();
        ASSERT_TRUE(provider);
        EXPECT_EQ(context, provider->getKeyStorageContext(KST_PKCS, "a"));
    }
}

TEST(test_keystoragecontext, desfire_authentications_use_the_contexts_of_the_chip)
{
    const auto key     = makeStoredKey("a");
    const auto storage = key->getKeyStorage();
    const auto context = std::make_shared<FakeContext>("a", makeKey());
    const auto prepare = [&](const std::shared_ptr<DESFireChip> &chip, Commands &card) {
        chip->setHasRealUID(true);
        chip->setKeyStorageContextProvider(makeRegistry({context}));
        card.setChip(chip);
    };

    const auto ev1Chip = std::make_shared<DESFireEV1Chip>();
    EV1NativeCard native(makeKey());
    prepare(ev1Chip, native);
    ev1Chip->getCrypto()->setKey(0, 0, 1, key);
    native.authenticateAES(1);
    EXPECT_EQ(ev1SessionKey(native.rnda, makeRndB()), ev1Chip->getCrypto()->d_sessionKey);

    const auto isoChip = std::make_shared<DESFireEV1Chip>();
    EV1ISOCard iso(makeKey());
    prepare(isoChip, iso);
    iso.iso_authenticate(1, key);
    EXPECT_EQ(ev1SessionKey(iso.simulator->rnda, makeRndB()), isoChip->getCrypto()->d_sessionKey);

    const auto ev2Chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard ev2(makeKey());
    prepare(ev2Chip, ev2);
    ev2.authenticateEV2First(1, key);
    EXPECT_EQ(CM_EV2, ev2Chip->getCrypto()->d_auth_method);

    const auto duoxChip = std::make_shared<DUOXChip>();
    DUOXNonFirstCard duox(makeKey());
    duox.first = true;
    prepare(duoxChip, duox);
    duox.authenticateEV2First(1, key);
    EXPECT_EQ(CM_DUOX, duoxChip->getCrypto()->d_auth_method);

    EXPECT_GE(context->bindings, 4);
    EXPECT_EQ(storage, key->getKeyStorage()) << "The key of the caller was changed";
}

TEST(test_keystoragecontext, one_key_can_be_used_with_two_readers)
{
    const auto key = makeStoredKey("a");
    for (const auto &secret : {ByteVector(16, 0x01), ByteVector(16, 0x02)})
    {
        const auto chip = std::make_shared<DESFireEV2Chip>();
        chip->setKeyStorageContextProvider(
            makeRegistry({std::make_shared<FakeContext>("a", secret)}));
        EV2AuthenticationCard card(secret);
        card.setChip(chip);
        EXPECT_NO_THROW(card.authenticateEV2First(1, key));
    }
}

TEST(test_keystoragecontext, desfire_reports_a_missing_context_before_using_the_card)
{
    const auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(makeKey());
    card.setChip(chip);
    expectError("context 'a'", [&] { card.authenticateEV2First(1, makeStoredKey("a")); });
    chip->setKeyStorageContextProvider(makeRegistry({std::make_shared<FakeContext>("b")}));
    expectError("context 'a'", [&] { card.authenticateEV2First(1, makeStoredKey("a")); });
    EXPECT_EQ(0, card.frames);
}

TEST(test_keystoragecontext, desfire_change_key_uses_the_contexts_of_both_keys)
{
    // Both keys are derived from master keys that stay in their storage.
    const ByteVector oldMaster(16, 0x51), newMaster(16, 0x52), input = {1, 2, 3, 4};
    const auto derive = [&](const ByteVector &master) {
        return NXPAV2KeyDiversification(input).getDiversifiedKey(makeMemoryKey(master), input);
    };
    const auto oldKey = makeStoredKey("old");
    const auto newKey = makeStoredKey("new");
    oldKey->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
    newKey->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
    const auto newStorage = newKey->getKeyStorage();

    const auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setKeyStorageContextProvider(
        makeRegistry({std::make_shared<FakeContext>("old", oldMaster),
                      std::make_shared<FakeContext>("new", newMaster)}));
    ChangeKeyCard card(makeKey());
    card.setChip(chip);
    const auto crypto    = chip->getCrypto();
    crypto->d_currentAid = 0x010203;
    card.authenticate(1, makeMemoryKey(makeKey()));
    crypto->setKey(crypto->d_currentAid, 0, 2, oldKey);
    card.changeKey(2, newKey);

    ASSERT_EQ(33U, card.changeKeyData.size());
    const auto clear = AESHelper::AESDecrypt(
        ByteVector(card.changeKeyData.begin() + 1, card.changeKeyData.end()),
        crypto->d_sessionKey, {});
    auto expected          = derive(newMaster);
    const auto expectedOld = derive(oldMaster);
    for (size_t i = 0; i < expected.size(); ++i)
        expected[i] ^= expectedOld[i];
    EXPECT_EQ(expected, ByteVector(clear.begin(), clear.begin() + 16));
    EXPECT_EQ(newStorage, newKey->getKeyStorage()) << "The key of the caller was changed";
}

TEST(test_keystoragecontext, tpm_storage_refers_to_a_context)
{
    TPMKeyStorage alone;
    alone.setHandle(0x81010002);
    EXPECT_FALSE(alone.needsContext());
    boost::property_tree::ptree tree;
    alone.serialize(tree);
    EXPECT_FALSE(tree.get_child("TPMKeyStorage").get_child_optional("ContextName"));

    // An empty name is a name.
    for (const std::string name : {"", "tpm"})
    {
        TPMKeyStorage storage;
        storage.setHandle(0x81010002);
        storage.setContextName(name);
        boost::property_tree::ptree node;
        storage.serialize(node);
        TPMKeyStorage loaded;
        loaded.unSerialize(node.get_child("TPMKeyStorage"));
        EXPECT_TRUE(loaded.needsContext());
        EXPECT_EQ(name, loaded.getContextName());
        loaded.unSerialize(tree.get_child("TPMKeyStorage"));
        EXPECT_FALSE(loaded.needsContext());
    }
}

TEST(test_keystoragecontext, tpm_context_binds_keys)
{
    const auto context = std::make_shared<TPMKeyStorageContext>("tpm");
    context->setAuthorization({0x12, 0x34});
    const auto storage = std::make_shared<TPMKeyStorage>();
    storage->setHandle(0x81010002);
    storage->setContextName("tpm");
    const auto key = makeMemoryKey(makeKey());
    key->setKeyStorage(storage);
    expectError("must be bound to its context 'tpm'",
                [&] { storage->aesEncrypt(ByteVector(16), ByteVector(16), key); });

    const std::shared_ptr<KeyStorageContextProvider> provider = makeRegistry({context});
    const auto bound = std::dynamic_pointer_cast<TPMKeyStorage>(
        bindKeyStorage(key, provider)->getKeyStorage());
    ASSERT_TRUE(bound);
    EXPECT_FALSE(bound->needsContext());
    EXPECT_EQ(0x81010002U, bound->getHandle());
    EXPECT_FALSE(context->isOpen());
    expectError("requires a key with a TPM key storage",
                [&] { context->bind(makeMemoryKey(makeKey())); });
}

TEST(test_keystoragecontext, tpm_context_is_saved_without_its_authorization)
{
    const auto context = std::make_shared<TPMKeyStorageContext>("tpm");
    context->setAuthorization({0x12, 0x34});
    boost::property_tree::ptree tree;
    makeRegistry({context})->serialize(tree);
    auto node = tree.get_child("KeyStorageContexts");
    // Only its type, its name, and if it is required.
    EXPECT_EQ(3U, node.get_child("TPMKeyStorageContext").size());

    KeyStorageContextRegistry loaded;
    loaded.unSerialize(node);
    EXPECT_TRUE(std::dynamic_pointer_cast<TPMKeyStorageContext>(
        loaded.getKeyStorageContext(KST_TPM, "tpm")));
}

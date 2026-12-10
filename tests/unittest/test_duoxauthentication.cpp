#include <gtest/gtest.h>

#include "desfire_test_cards.hpp"

#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav1keydiversification.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/myexception.hpp>

using namespace logicalaccess;

namespace
{
class RecordingMemoryStorage : public ComputerMemoryKeyStorage
{
  public:
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override
    {
        lastKey = key;
        return ComputerMemoryKeyStorage::aesEncrypt(data, iv, key);
    }

    std::weak_ptr<Key> lastKey;
};

class InvalidLengthDiversification : public NXPAV2KeyDiversification
{
  public:
    using NXPAV2KeyDiversification::NXPAV2KeyDiversification;
    ByteVector getDiversifiedKey(std::shared_ptr<Key>, ByteVector) override
    {
        return ByteVector(15, 0);
    }
};

class InvalidDerivedStorage : public ExternalAESStorage
{
  public:
    using ExternalAESStorage::ExternalAESStorage;
    void diversifyKey(std::shared_ptr<Key> key, const ByteVector &) override
    {
        key->setKeyStorage(nullptr);
    }
};
} // namespace

TEST(DESFireEV2AuthenticationTest, DUOXUsesExternalAESForFirstAndNonFirst)
{
    const ByteVector ti = {5, 6, 7, 8};
    for (const auto &secret : {makeKey(), makeAES256Key()})
    {
        for (const bool first : {true, false})
        {
            for (const auto mode : {CM_EV2, CM_DUOX})
            {
                auto chip = std::make_shared<DUOXChip>();
                auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
                DUOXNonFirstCard card(secret);
                card.first = first;
                card.setChip(chip);
                crypto->initializeSecureMessagingState();
                crypto->setTI(ti);
                crypto->setCmdCtr(0x1234);
                crypto->d_auth_method = mode;
                auto storage = std::make_shared<ExternalAESStorage>(secret);
                auto key = std::make_shared<DESFireKey>();
                key->setKeyType(secret.size() == 16 ? DF_KEY_AES : DF_KEY_AES256);
                key->setKeyStorage(storage);

                if (first)
                    card.authenticateEV2First(1, key, false, {0x10, 0x20});
                else
                    card.authenticateEV2NonFirst(1, key);

                const auto expected = crypto->deriveSessionKeys(secret, card.rnda, makeRndB());
                EXPECT_EQ(expected.first, crypto->d_sessionKey);
                EXPECT_EQ(expected.second, crypto->d_macSessionKey);
                EXPECT_EQ(first ? 0 : 0x1234, crypto->getCmdCtr());
                EXPECT_EQ(first ? CM_DUOX : mode, crypto->d_auth_method);
                EXPECT_EQ(2, card.frames);
                EXPECT_EQ(2, storage->decryptions);
                EXPECT_EQ(secret.size() == 16 ? 5 : 9, storage->encryptions);
                DUOXCrypto expectedCrypto;
                expectedCrypto.initializeSecureMessagingState();
                expectedCrypto.setTI(first ? ByteVector{1, 2, 3, 4} : ti);
                expectedCrypto.setCmdCtr(first ? 0 : 0x1234);
                expectedCrypto.d_auth_method = first ? CM_DUOX : mode;
                expectedCrypto.d_macSessionKey = expected.second;
                EXPECT_EQ(expectedCrypto.generateMAC(0x60, {}), crypto->generateMAC(0x60, {}));
            }
        }
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXUsesEndToEndStorageForFirstAndNonFirst)
{
    const ByteVector ti = {5, 6, 7, 8};
    for (const auto &secret : {makeKey(), makeAES256Key()})
    {
        for (const bool first : {true, false})
        {
            for (const auto mode : {CM_EV2, CM_DUOX})
            {
                auto chip = std::make_shared<DUOXChip>();
                auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
                DUOXNonFirstCard card(secret);
                card.first = first;
                card.setChip(chip);
                crypto->initializeSecureMessagingState();
                crypto->setTI(ti);
                crypto->setCmdCtr(0x1234);
                crypto->d_auth_method = mode;
                auto storage = std::make_shared<EndToEndEV2Storage>(secret);
                auto key = std::make_shared<DESFireKey>();
                key->setKeyType(secret.size() == 16 ? DF_KEY_AES : DF_KEY_AES256);
                key->setKeyStorage(storage);

                if (first)
                    card.authenticateEV2First(1, key, true, {0x10, 0x20});
                else
                    card.authenticateEV2NonFirst(1, key);

                const auto expected = crypto->deriveSessionKeys(secret, card.rnda, makeRndB());
                EXPECT_EQ(expected.first, crypto->d_sessionKey);
                EXPECT_EQ(expected.second, crypto->d_macSessionKey);
                EXPECT_EQ(first ? (ByteVector{1, 2, 3, 4}) : ti, crypto->getTI());
                EXPECT_EQ(first ? 0 : 0x1234, crypto->getCmdCtr());
                EXPECT_EQ(first ? CM_DUOX : mode, crypto->d_auth_method);
                EXPECT_EQ(first ? DESFireAuthenticationMode::DUOXFirst
                                : DESFireAuthenticationMode::DUOXNonFirst, storage->lastMode);
                EXPECT_EQ(first ? 0x81 : 0x01, card.lastKeyNo);
                EXPECT_EQ(2, card.frames);
                if (first)
                {
                    EXPECT_TRUE(storage->lastOptions.secondaryApplication);
                    EXPECT_EQ((ByteVector{0x10, 0x20}), storage->lastOptions.pcdCapabilities);
                }
                else
                {
                    EXPECT_EQ(ti, storage->lastOptions.transactionIdentifier);
                    EXPECT_EQ(0x1234, storage->lastOptions.commandCounter);
                }
                DUOXCrypto expectedCrypto;
                expectedCrypto.initializeSecureMessagingState();
                expectedCrypto.setTI(first ? ByteVector{1, 2, 3, 4} : ti);
                expectedCrypto.setCmdCtr(first ? 0 : 0x1234);
                expectedCrypto.d_auth_method = first ? CM_DUOX : mode;
                expectedCrypto.d_macSessionKey = expected.second;
                EXPECT_EQ(expectedCrypto.generateMAC(0x60, {}), crypto->generateMAC(0x60, {}));
            }
        }
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXEndToEndStorageFailuresInvalidateSession)
{
    for (const bool first : {true, false})
    {
        for (const bool invalidResult : {true, false})
        {
            auto chip = std::make_shared<DUOXChip>();
            auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
            DUOXNonFirstCard card(makeKey());
            card.setChip(chip);
            crypto->initializeSecureMessagingState();
            crypto->d_sessionKey = ByteVector(16, 0x11);
            crypto->d_macSessionKey = ByteVector(16, 0x22);
            crypto->setTI({5, 6, 7, 8});
            crypto->setCmdCtr(0x1234);
            crypto->d_auth_method = CM_DUOX;
            auto storage = std::make_shared<EndToEndEV2Storage>(makeKey());
            storage->invalidResult = invalidResult;
            storage->fail = !invalidResult;
            auto key = std::make_shared<DESFireKey>();
            key->setKeyType(DF_KEY_AES);
            key->setKeyStorage(storage);

            if (first)
                EXPECT_ANY_THROW(card.authenticateEV2First(1, key));
            else
                EXPECT_ANY_THROW(card.authenticateEV2NonFirst(1, key));
            EXPECT_TRUE(crypto->d_sessionKey.empty());
            EXPECT_TRUE(crypto->d_macSessionKey.empty());
            EXPECT_TRUE(crypto->getTI().empty());
            EXPECT_EQ(0, crypto->getCmdCtr());
            EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
            EXPECT_EQ(0, card.frames);
        }
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXMemoryDiversificationStillWorks)
{
    const ByteVector divInput = {1, 2, 3, 4};
    for (const bool first : {true, false})
    {
        auto key = std::make_shared<DESFireKey>(makeKey());
        key->setKeyType(DF_KEY_AES);
        auto diversification = std::make_shared<NXPAV2KeyDiversification>(divInput);
        key->setKeyDiversification(diversification);
        auto storage = std::make_shared<RecordingMemoryStorage>();
        key->setKeyStorage(storage);
        const ByteVector diversified = diversification->getDiversifiedKey(key, divInput);
        auto chip = std::make_shared<DUOXChip>();
        auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
        crypto->initializeSecureMessagingState();
        crypto->d_auth_method = CM_DUOX;
        DUOXNonFirstCard card(diversified);
        card.first = first;
        card.setChip(chip);

        if (first)
            card.authenticateEV2First(1, key);
        else
            card.authenticateEV2NonFirst(1, key);

        const auto expected = crypto->deriveSessionKeys(diversified, card.rnda, makeRndB());
        EXPECT_EQ(expected.first, crypto->d_sessionKey);
        EXPECT_EQ(expected.second, crypto->d_macSessionKey);
        EXPECT_EQ(makeKey(), key->getData());
        EXPECT_TRUE(storage->lastKey.expired());
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXUsesUnchangedMemoryKeyDirectly)
{
    for (const bool empty : {false, true})
    {
        const ByteVector secret = empty ? ByteVector(16, 0) : makeKey();
        auto key = std::make_shared<DESFireKey>(secret);
        key->setKeyType(DF_KEY_AES);
        if (empty)
            key->clear();
        auto storage = std::make_shared<RecordingMemoryStorage>();
        key->setKeyStorage(storage);
        auto chip = std::make_shared<DUOXChip>();
        DUOXNonFirstCard card(secret);
        card.first = true;
        card.setChip(chip);

        card.authenticateEV2First(1, key);

        EXPECT_EQ(key, storage->lastKey.lock());
        EXPECT_EQ(secret, key->getData());
        EXPECT_EQ(empty, key->isEmpty());
        const auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
        const auto expected = crypto->deriveSessionKeys(secret, card.rnda, makeRndB());
        EXPECT_EQ(expected.first, crypto->d_sessionKey);
        EXPECT_EQ(expected.second, crypto->d_macSessionKey);
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXUsesStorageDiversificationWithoutExportingMaster)
{
    const ByteVector divInput = {1, 2, 3, 4};
    for (const auto &derived : {makeKey(), makeAES256Key()})
    {
        for (const bool first : {true, false})
        {
            const ByteVector master(derived.size(), 0x55);
            auto storage = std::make_shared<ExternalDiversifyingStorage>(master, derived, divInput);
            auto key = std::make_shared<DESFireKey>();
            key->setKeyType(derived.size() == 16 ? DF_KEY_AES : DF_KEY_AES256);
            key->setKeyStorage(storage);
            key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(divInput));
            const ByteVector originalData = key->getData();
            auto chip = std::make_shared<DUOXChip>();
            auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
            crypto->initializeSecureMessagingState();
            crypto->setCmdCtr(0x1234);
            crypto->d_auth_method = CM_DUOX;
            DUOXNonFirstCard card(derived);
            card.first = first;
            card.setChip(chip);

            if (first)
                card.authenticateEV2First(1, key);
            else
                card.authenticateEV2NonFirst(1, key);

            const auto expected = crypto->deriveSessionKeys(derived, card.rnda, makeRndB());
            EXPECT_EQ(expected.first, crypto->d_sessionKey);
            EXPECT_EQ(expected.second, crypto->d_macSessionKey);
            EXPECT_EQ(first ? 0 : 0x1234, crypto->getCmdCtr());
            EXPECT_EQ(1, storage->diversifications);
            EXPECT_EQ(0, storage->encryptions);
            EXPECT_EQ(2, storage->derivedStorage->decryptions);
            EXPECT_EQ(storage, key->getKeyStorage());
            EXPECT_EQ(originalData, key->getData());
        }
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXRejectsInvalidMemoryDiversificationLength)
{
    for (const bool first : {true, false})
    {
        auto key = std::make_shared<DESFireKey>(makeKey());
        key->setKeyType(DF_KEY_AES);
        key->setKeyDiversification(std::make_shared<InvalidLengthDiversification>(ByteVector{1}));
        auto chip = std::make_shared<DUOXChip>();
        auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
        crypto->d_auth_method = CM_DUOX;
        DUOXNonFirstCard card(makeKey());
        card.first = first;
        card.setChip(chip);

        if (first)
            EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
        else
            EXPECT_THROW(card.authenticateEV2NonFirst(1, key), LibLogicalAccessException);
        EXPECT_EQ(0, card.frames);
        EXPECT_EQ(makeKey(), key->getData());
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXRejectsInvalidStorageDiversificationResult)
{
    for (const bool first : {true, false})
    {
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        auto storage = std::make_shared<InvalidDerivedStorage>(makeKey());
        key->setKeyStorage(storage);
        key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(ByteVector{1}));
        auto chip = std::make_shared<DUOXChip>();
        auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
        crypto->d_auth_method = CM_DUOX;
        DUOXNonFirstCard card(makeKey());
        card.first = first;
        card.setChip(chip);

        if (first)
            EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
        else
            EXPECT_THROW(card.authenticateEV2NonFirst(1, key), LibLogicalAccessException);
        EXPECT_EQ(0, card.frames);
        EXPECT_EQ(storage, key->getKeyStorage());
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXUsesNativeStorageCmac)
{
    const ByteVector secret = makeAES256Key();
    auto storage = std::make_shared<ExternalAESStorage>(secret);
    storage->nativeCmac = true;
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES256);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DUOXChip>();
    DUOXNonFirstCard card(secret);
    card.first = true;
    card.setChip(chip);

    card.authenticateEV2First(1, key);

    auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
    const auto expected = crypto->deriveSessionKeys(secret, card.rnda, makeRndB());
    EXPECT_EQ(expected.first, crypto->d_sessionKey);
    EXPECT_EQ(expected.second, crypto->d_macSessionKey);
    EXPECT_EQ(4, storage->macs);
    EXPECT_EQ(1, storage->encryptions);
}

TEST(DESFireEV2AuthenticationTest, DUOXRejectsExternalDiversificationAndAuthenticationFailures)
{
    for (const bool first : {true, false})
    {
        auto chip = std::make_shared<DUOXChip>();
        auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
        DUOXNonFirstCard card(makeKey());
        card.first = first;
        card.setChip(chip);
        crypto->setIdentifier(makeUID());
        auto storage = std::make_shared<ExternalAESStorage>(makeKey());
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyStorage(storage);
        key->setKeyDiversification(std::make_shared<NXPAV1KeyDiversification>());
        crypto->d_auth_method = CM_DUOX;

        if (first)
            EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
        else
            EXPECT_THROW(card.authenticateEV2NonFirst(1, key), LibLogicalAccessException);
        EXPECT_EQ(0, card.frames);
        EXPECT_EQ(first ? CM_LEGACY : CM_DUOX, crypto->d_auth_method);

        key->setKeyDiversification(nullptr);
        crypto->d_auth_method = CM_DUOX;
        crypto->d_sessionKey = ByteVector(16, 0x11);
        crypto->d_macSessionKey = ByteVector(16, 0x22);
        storage->invalidCmac = true;
        if (first)
            EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
        else
            EXPECT_THROW(card.authenticateEV2NonFirst(1, key), LibLogicalAccessException);
        EXPECT_EQ(2, card.frames);
        EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
        EXPECT_EQ(ByteVector(16, 0), crypto->d_sessionKey);
        EXPECT_EQ(ByteVector(16, 0), crypto->d_macSessionKey);
        EXPECT_EQ(0, crypto->getCmdCtr());

        card.frames = 0;
        card.invalidResponse = true;
        storage->invalidCmac = false;
        crypto->d_auth_method = CM_DUOX;
        if (first)
            EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
        else
            EXPECT_THROW(card.authenticateEV2NonFirst(1, key), LibLogicalAccessException);
        EXPECT_EQ(2, card.frames);
        EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
    }
}

TEST(DESFireEV2AuthenticationTest, DUOXNonFirstPreservesStateAndDerivesBothKeySizes)
{
    const ByteVector ti = {1, 2, 3, 4};
    for (const auto &secret : {makeKey(), makeAES256Key()})
    {
        for (const auto mode : {CM_EV2, CM_DUOX})
        {
            auto chip = std::make_shared<DUOXChip>();
            auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
            DUOXNonFirstCard card(secret);
            card.setChip(chip);
            crypto->initializeSecureMessagingState();
            crypto->setTI(ti);
            crypto->setCmdCtr(0x1234);
            crypto->d_auth_method = mode;
            auto key = std::make_shared<DESFireKey>();
            key->setKeyType(secret.size() == 16 ? DF_KEY_AES : DF_KEY_AES256);
            key->setData(secret);

            card.authenticateEV2NonFirst(1, key);

            const auto expected = crypto->deriveSessionKeys(secret, card.rnda, makeRndB());
            EXPECT_EQ(expected.first, crypto->d_sessionKey);
            EXPECT_EQ(expected.second, crypto->d_macSessionKey);
            EXPECT_EQ(secret.size(), crypto->d_sessionKey.size());
            EXPECT_EQ(secret.size(), crypto->d_macSessionKey.size());
            EXPECT_EQ(0x1234, crypto->getCmdCtr());
            EXPECT_EQ(mode, crypto->d_auth_method);
            EXPECT_EQ(2, card.frames);

            DUOXCrypto expectedCrypto;
            expectedCrypto.initializeSecureMessagingState();
            expectedCrypto.setTI(ti);
            expectedCrypto.setCmdCtr(0x1234);
            expectedCrypto.d_auth_method = mode;
            expectedCrypto.d_macSessionKey = expected.second;
            EXPECT_EQ(expectedCrypto.generateMAC(0x60, {}), crypto->generateMAC(0x60, {}));
        }
    }
}


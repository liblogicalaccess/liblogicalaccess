#include <gtest/gtest.h>

#include "desfire_test_cards.hpp"

#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav1keydiversification.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/myexception.hpp>

using namespace logicalaccess;

namespace
{
class NativeDESAuthenticationStorage : public KeyStorage, public DESFireKeyAuthentication
{
  public:
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "NativeDESAuthenticationStorage"; }
    bool supportsAuthentication(DESFireAuthenticationMode mode) const override
    {
        return mode == DESFireAuthenticationMode::Legacy ||
               mode == DESFireAuthenticationMode::EV1NativeISO;
    }

    DESFireAuthenticationResult authenticate(
        DESFireAuthenticationMode mode, std::uint8_t,
        std::shared_ptr<DESFireKey> key, const ByteVector &, const Exchange &,
        std::shared_ptr<ISO7816Commands>, const DESFireAuthenticationOptions &options) override
    {
        lastMode = mode;
        lastAlgorithm = options.algorithm;
        const auto size = key->getKeyType() == DF_KEY_3K3DES && !invalid ? 24U : 16U;
        return {ByteVector(size, 0x42), {}, {}, 0};
    }

    DESFireAuthenticationMode lastMode = DESFireAuthenticationMode::EV2First;
    DESFireISOAlgorithm lastAlgorithm = DF_ALG_BY_CONTEXT;
    bool invalid = false;
};

class ExportableKeyStorage : public KeyStorage
{
  public:
    explicit ExportableKeyStorage(ByteVector secret) : secret_(std::move(secret)) {}
    KeyStorageType getType() const override { return KST_READER_MEMORY; }
    std::string getDefaultXmlNodeName() const override { return "ExportableKeyStorage"; }
    ByteVector exportKeyData(std::shared_ptr<Key> key) override
    {
        ++exports;
        if (!exportable)
            return KeyStorage::exportKeyData(key);
        return secret_;
    }
    int exports = 0;
    bool exportable = true;
  private:
    ByteVector secret_;
};

class EV3AuthenticationCard : public DESFireEV3ISO7816Commands
{
  public:
    explicit EV3AuthenticationCard(ByteVector secret) : simulator_(std::move(secret)) {}
    ByteVector rnda;

  protected:
    ISO7816Response transmit_plain(unsigned char ins, const ByteVector &data,
                                   unsigned char le, bool forceLc) override
    {
        auto response = simulator_.respond(ins, data, le, forceLc);
        rnda = simulator_.rnda;
        return response;
    }

  private:
    class Simulator : public EV2AuthenticationCard
    {
      public:
        using EV2AuthenticationCard::EV2AuthenticationCard;
        ISO7816Response respond(unsigned char ins, const ByteVector &data, unsigned char le, bool forceLc)
        {
            return transmit_plain(ins, data, le, forceLc);
        }
    };
    Simulator simulator_;
};

class EV1DESISOSimulator : public ISO7816ISO7816Commands
{
  public:
    explicit EV1DESISOSimulator(ByteVector secret)
        : secret_(std::move(secret)), challengeLength_(secret_.size() == 24 ? 16 : 8) {}

    ByteVector getChallenge(unsigned int length) override
    {
        if (length != challengeLength_)
            throw std::runtime_error("Unexpected DES challenge length");
        ++commands;
        return ByteVector(challengeLength_, 0x24);
    }
    void externalAuthenticate(unsigned char algorithm, bool, unsigned char,
                              const ByteVector &data) override
    {
        ++commands;
        if (algorithm != (challengeLength_ == 8 ? DF_ALG_2K3DES : DF_ALG_3K3DES) ||
            data.size() != 2 * challengeLength_)
            throw std::runtime_error("Unexpected DES external authentication");
        const auto clear = DESHelper::DESDecrypt(data, secret_, {});
        rnda.assign(clear.begin(), clear.begin() + challengeLength_);
        if (ByteVector(clear.begin() + challengeLength_, clear.end()) != ByteVector(challengeLength_, 0x24))
            throw std::runtime_error("Invalid DES card challenge");
        iv_.assign(data.end() - 8, data.end());
    }
    ByteVector internalAuthenticate(unsigned char, bool, unsigned char, const ByteVector &rnd,
                                    unsigned int length) override
    {
        ++commands;
        if (length != 2 * challengeLength_ || rnd.size() != challengeLength_)
            throw std::runtime_error("Unexpected DES internal authentication");
        ByteVector response(challengeLength_, 0x35);
        response.insert(response.end(), rnd.begin(), rnd.end());
        return DESHelper::DESEncrypt(response, secret_, iv_);
    }

    int commands = 0;
    ByteVector rnda;
  private:
    ByteVector secret_;
    std::size_t challengeLength_;
    ByteVector iv_;
};

class EV1DESISOCard : public DESFireEV1ISO7816Commands
{
  public:
    explicit EV1DESISOCard(ByteVector secret)
        : simulator(std::make_shared<EV1DESISOSimulator>(std::move(secret))) {}
    std::shared_ptr<ISO7816Commands> getISO7816Commands() const override { return simulator; }
    std::shared_ptr<EV1DESISOSimulator> simulator;
};
} // namespace

TEST(DESFireEV2AuthenticationTest, EV1NativeAESUsesStorageDiversification)
{
    for (int variant = 0; variant < 5; ++variant)
    {
        SCOPED_TRACE(variant);
        const auto test = makeAuthenticationCase(variant);
        auto chip = std::make_shared<DESFireEV1Chip>();
        chip->setHasRealUID(true);
        auto crypto = chip->getCrypto();
        EV1NativeCard card(test.secret);
        card.setChip(chip);
        crypto->setKey(crypto->d_currentAid, 0, 1, test.key);
        ASSERT_EQ(DF_KEY_AES, crypto->getKey(0, 1)->getKeyType());
        const ByteVector originalData = test.key->getData();
        const auto originalStorage = test.key->getKeyStorage();

        card.authenticateAES(1);

        EXPECT_EQ(ev1SessionKey(card.rnda, makeRndB()), crypto->d_sessionKey);
        EXPECT_EQ(CM_EV1, crypto->d_auth_method);
        EXPECT_EQ(2, card.frames);
        EXPECT_EQ(originalData, test.key->getData());
        EXPECT_EQ(originalStorage, test.key->getKeyStorage());
    }
}

TEST(DESFireEV2AuthenticationTest, EV1ISOAESUsesStorageDiversification)
{
    for (int variant = 0; variant < 5; ++variant)
    {
        const auto test = makeAuthenticationCase(variant);
        auto chip = std::make_shared<DESFireEV1Chip>();
        chip->setHasRealUID(true);
        EV1ISOCard card(test.secret);
        card.setChip(chip);
        const ByteVector originalData = test.key->getData();
        const auto originalStorage = test.key->getKeyStorage();

        card.iso_authenticate(1, test.key);

        EXPECT_EQ(ev1SessionKey(card.simulator->rnda, makeRndB()), chip->getCrypto()->d_sessionKey);
        EXPECT_EQ(CM_EV1_ISO, chip->getCrypto()->d_auth_method);
        EXPECT_EQ(3, card.simulator->commands);
        EXPECT_EQ(originalData, test.key->getData());
        EXPECT_EQ(originalStorage, test.key->getKeyStorage());
    }
}

TEST(DESFireEV2AuthenticationTest, EndToEndStorageAuthenticatesEV1NativeAndISO)
{
    const ByteVector input = {1, 2, 3, 4};
    auto storage = std::make_shared<EndToEndEV2Storage>(makeKey());
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));
    const auto original = key->getData();

    auto nativeChip = std::make_shared<DESFireEV1Chip>();
    EV1NativeCard nativeCard(makeKey());
    nativeCard.setChip(nativeChip);
    nativeCard.authenticate(1, key);
    EXPECT_EQ(DESFireAuthenticationMode::EV1NativeAES, storage->lastMode);
    EXPECT_EQ(ev1SessionKey(nativeCard.rnda, makeRndB()), nativeChip->getCrypto()->d_sessionKey);
    EXPECT_EQ(CM_EV1, nativeChip->getCrypto()->d_auth_method);
    EXPECT_EQ(2, nativeCard.frames);
    EXPECT_EQ(input, storage->lastDiversification);
    EXPECT_EQ(original, key->getData());
    EXPECT_EQ(original, nativeChip->getCrypto()->getKey(0, 1)->getData());

    auto isoChip = std::make_shared<DESFireEV1Chip>();
    EV1ISOCard isoCard(makeKey());
    isoCard.setChip(isoChip);
    isoCard.iso_authenticate(1, key);
    EXPECT_EQ(DESFireAuthenticationMode::ISO7816, storage->lastMode);
    EXPECT_EQ(DF_ALG_AES, storage->lastAlgorithm);
    EXPECT_EQ(ev1SessionKey(isoCard.simulator->rnda, makeRndB()), isoChip->getCrypto()->d_sessionKey);
    EXPECT_EQ(CM_EV1_ISO, isoChip->getCrypto()->d_auth_method);
    EXPECT_EQ(3, isoCard.simulator->commands);
    EXPECT_EQ(2, storage->calls);
}

TEST(DESFireEV2AuthenticationTest, EndToEndStorageSupportsLegacyAndThreeKeyDES)
{
    auto storage = std::make_shared<NativeDESAuthenticationStorage>();
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_DES);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DESFireEV1Chip>();
    EV1NativeCard card(makeKey());
    card.setChip(chip);
    card.authenticate(1, key);
    EXPECT_EQ(DESFireAuthenticationMode::Legacy, storage->lastMode);
    EXPECT_EQ(ByteVector(16, 0x42), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(CM_LEGACY, chip->getCrypto()->d_auth_method);

    key->setKeyType(DF_KEY_3K3DES);
    card.authenticate(1, key);
    EXPECT_EQ(DESFireAuthenticationMode::EV1NativeISO, storage->lastMode);
    EXPECT_EQ(DF_ALG_3K3DES, storage->lastAlgorithm);
    EXPECT_EQ(ByteVector(24, 0x42), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(CM_EV1, chip->getCrypto()->d_auth_method);
    EXPECT_EQ(8, chip->getCrypto()->d_mac_size);

    storage->invalid = true;
    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
    EXPECT_TRUE(chip->getCrypto()->d_sessionKey.empty());
    EXPECT_EQ(CM_LEGACY, chip->getCrypto()->d_auth_method);
}

TEST(DESFireEV2AuthenticationTest, ISOStorageIdentifiesPiccMasterKey)
{
    struct TestCase
    {
        unsigned int aid;
        std::uint8_t keyno;
        bool isPiccMasterKey;
    };
    for (const auto &test : {TestCase{0, 0, true}, TestCase{0, 1, false},
                             TestCase{0x010203, 0, false}})
    {
        auto storage = std::make_shared<EndToEndEV2Storage>(makeKey());
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyStorage(storage);
        auto chip = std::make_shared<DESFireEV1Chip>();
        EV1ISOCard card(makeKey());
        card.setChip(chip);
        chip->getCrypto()->d_currentAid = test.aid;
        card.iso_authenticate(test.keyno, key);

        EXPECT_EQ(test.isPiccMasterKey, storage->lastOptions.isPiccMasterKey);
        EXPECT_EQ(test.isPiccMasterKey, card.simulator->externalIsPiccMasterKey);
        EXPECT_EQ(test.isPiccMasterKey, card.simulator->internalIsPiccMasterKey);
    }
}

TEST(DESFireEV2AuthenticationTest, ISOAuthenticationUsesExportableDESStorage)
{
    for (const auto &test : {std::make_pair(DF_KEY_DES, ByteVector(16, 0)),
                             std::make_pair(DF_KEY_DES, ByteVector{0x10, 0x10, 0x10, 0x10,
                                                                  0x10, 0x10, 0x10, 0x10,
                                                                  0x20, 0x20, 0x20, 0x20,
                                                                  0x20, 0x20, 0x20, 0x20}),
                             std::make_pair(DF_KEY_3K3DES, ByteVector(24, 0))})
    {
        for (const bool genericEntry : {false, true})
        {
            const auto &secret = test.second;
            auto storage = std::make_shared<ExportableKeyStorage>(secret);
            auto key = std::make_shared<DESFireKey>();
            key->setKeyType(test.first);
            key->setKeyStorage(storage);
            const auto originalData = key->getData();
            auto chip = std::make_shared<DESFireEV1Chip>();
            chip->setHasRealUID(true);
            EV1DESISOCard card(secret);
            card.setChip(chip);

            if (genericEntry)
                card.authenticate(1, key);
            else
                card.iso_authenticate(1, key);

            EXPECT_EQ(1, storage->exports);
            EXPECT_EQ(3, card.simulator->commands);
            EXPECT_EQ(secret.size(), chip->getCrypto()->d_sessionKey.size());
            EXPECT_EQ(CM_EV1_ISO, chip->getCrypto()->d_auth_method);
            EXPECT_EQ(storage, key->getKeyStorage());
            EXPECT_EQ(originalData, key->getData());
        }
    }
}

TEST(DESFireEV2AuthenticationTest, ISOAuthenticationUsesExportableAESWithoutNativeAES)
{
    auto storage = std::make_shared<ExportableKeyStorage>(makeKey());
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    EV1ISOCard card(makeKey());
    card.setChip(chip);

    card.iso_authenticate(1, key);

    EXPECT_EQ(1, storage->exports);
    EXPECT_EQ(3, card.simulator->commands);
    EXPECT_EQ(ev1SessionKey(card.simulator->rnda, makeRndB()), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(CM_EV1_ISO, chip->getCrypto()->d_auth_method);
}

TEST(DESFireEV2AuthenticationTest, ISOAuthenticationRejectsNonExportableDESBeforeExchange)
{
    auto storage = std::make_shared<ExportableKeyStorage>(ByteVector(16, 0));
    storage->exportable = false;
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_DES);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DESFireEV1Chip>();
    EV1DESISOCard card(ByteVector(16, 0));
    card.setChip(chip);

    EXPECT_THROW(card.iso_authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(1, storage->exports);
    EXPECT_EQ(0, card.simulator->commands);
}

TEST(DESFireEV2AuthenticationTest, EV2AndEV3UseStorageDiversification)
{
    for (int variant = 0; variant < 5; ++variant)
    {
        const auto test = makeAuthenticationCase(variant);
        auto chip2 = std::make_shared<DESFireEV2Chip>();
        EV2AuthenticationCard card2(test.secret);
        card2.setChip(chip2);
        card2.authenticateEV2First(1, test.key);
        DESFireEV2Crypto expected2;
        expected2.generateSessionKey(test.secret, card2.rnda, makeRndB());
        auto actual2 = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip2->getCrypto());
        EXPECT_EQ(expected2.d_sessionKey, actual2->d_sessionKey);
        EXPECT_EQ(expected2.d_macSessionKey, actual2->d_macSessionKey);

        auto chip3 = std::make_shared<DESFireEV3Chip>();
        EV3AuthenticationCard card3(test.secret);
        card3.setChip(chip3);
        card3.authenticateEV2First(1, test.key);
        DESFireEV2Crypto expected3;
        expected3.generateSessionKey(test.secret, card3.rnda, makeRndB());
        auto actual3 = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip3->getCrypto());
        EXPECT_EQ(expected3.d_sessionKey, actual3->d_sessionKey);
        EXPECT_EQ(expected3.d_macSessionKey, actual3->d_macSessionKey);
    }
}

TEST(DESFireEV2AuthenticationTest, EndToEndStorageAuthenticatesThroughGenericEntryPoints)
{
    const ByteVector input = {1, 2, 3, 4};
    auto storage = std::make_shared<EndToEndEV2Storage>(makeKey());
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));

    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(makeKey());
    card.setChip(chip);
    chip->getCrypto()->d_currentAid = 0x010203;
    card.authenticateEV2First(1, key);

    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    DESFireEV2Crypto expected;
    expected.generateSessionKey(makeKey(), card.rnda, makeRndB());
    EXPECT_EQ(expected.d_sessionKey, crypto->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, crypto->d_macSessionKey);
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), crypto->getTI());
    EXPECT_EQ(CM_EV2, crypto->d_auth_method);
    expected.setTI({1, 2, 3, 4});
    expected.d_auth_method = CM_EV2;
    EXPECT_EQ(expected.desfireEncrypt({1, 2, 3}, {0x3d}),
              crypto->desfireEncrypt({1, 2, 3}, {0x3d}));
    EXPECT_EQ(2, card.frames);
    EXPECT_EQ(input, storage->lastDiversification);
    EXPECT_EQ(storage, key->getKeyStorage());
    EXPECT_EQ(key->getData(), crypto->getKey(0, 1)->getData());
    EXPECT_TRUE(storage->lastKey.expired());

    auto chip3 = std::make_shared<DESFireEV3Chip>();
    EV3AuthenticationCard card3(makeKey());
    card3.setChip(chip3);
    card3.authenticate(1, key);
    EXPECT_EQ(2, storage->calls);
    auto crypto3 = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip3->getCrypto());
    expected.generateSessionKey(makeKey(), card3.rnda, makeRndB());
    EXPECT_EQ(expected.d_sessionKey, crypto3->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, crypto3->d_macSessionKey);
}

TEST(DESFireEV2AuthenticationTest, EndToEndStorageFailureInvalidatesSession)
{
    auto storage = std::make_shared<EndToEndEV2Storage>(makeKey());
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(makeKey());
    card.setChip(chip);
    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());

    for (bool invalidResult : {false, true})
    {
        crypto->d_sessionKey = ByteVector(16, 1);
        crypto->d_macSessionKey = ByteVector(16, 2);
        crypto->setTI({1, 2, 3, 4});
        crypto->d_auth_method = CM_EV2;
        storage->fail = !invalidResult;
        storage->invalidResult = invalidResult;
        EXPECT_ANY_THROW(card.authenticateEV2First(1, key));
        EXPECT_TRUE(crypto->d_sessionKey.empty());
        EXPECT_TRUE(crypto->d_macSessionKey.empty());
        EXPECT_TRUE(crypto->getTI().empty());
        EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
        EXPECT_EQ(0, card.frames);
    }
}

TEST(DESFireEV2AuthenticationTest, UnsupportedDiversificationFailsBeforeAuthentication)
{
    const ByteVector input = {1, 2, 3, 4};
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(std::make_shared<ExternalAESStorage>(makeKey()));
    key->setKeyDiversification(std::make_shared<NXPAV1KeyDiversification>());

    auto chip1 = std::make_shared<DESFireEV1Chip>();
    chip1->setHasRealUID(true);
    EV1NativeCard nativeCard(makeKey());
    nativeCard.setChip(chip1);
    chip1->getCrypto()->setIdentifier(makeUID());
    chip1->getCrypto()->setKey(0, 0, 1, key);
    EXPECT_THROW(nativeCard.authenticateAES(1), LibLogicalAccessException);
    EXPECT_EQ(0, nativeCard.frames);

    EV1ISOCard isoCard(makeKey());
    isoCard.setChip(chip1);
    EXPECT_THROW(isoCard.iso_authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, isoCard.simulator->commands);

    auto chip2 = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard ev2Card(makeKey());
    ev2Card.setChip(chip2);
    chip2->getCrypto()->setIdentifier(makeUID());
    EXPECT_THROW(ev2Card.authenticateEV2First(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, ev2Card.frames);
}

TEST(DESFireEV2AuthenticationTest, UsesStorageOperationsWithoutExportingKey)
{
    const ByteVector secret = makeKey();
    auto storage = std::make_shared<ExternalAESStorage>(secret);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(secret);
    card.setChip(chip);

    card.authenticateEV2First(1, key);

    auto actual = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    DESFireEV2Crypto expected;
    expected.generateSessionKey(secret, card.rnda, makeRndB());
    EXPECT_EQ(expected.d_sessionKey, actual->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, actual->d_macSessionKey);
    EXPECT_EQ(CM_EV2, actual->d_auth_method);
    EXPECT_EQ(2, card.frames);
    EXPECT_EQ(2, storage->decryptions);
    EXPECT_EQ(5, storage->encryptions);
}

TEST(DESFireEV2AuthenticationTest, RejectsShortChallenge)
{
    const ByteVector secret = makeKey();
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(secret);
    card.setChip(chip);
    card.shortChallenge = true;
    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    crypto->d_sessionKey = ByteVector(16, 0x11);
    crypto->d_auth_method = CM_EV2;
    auto key = std::make_shared<DESFireKey>(secret);
    key->setKeyType(DF_KEY_AES);
    EXPECT_THROW(card.authenticateEV2First(1, key), LibLogicalAccessException);
    EXPECT_TRUE(crypto->d_sessionKey.empty());
    EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
}

TEST(DESFireEV2AuthenticationTest, UsesInMemoryKey)
{
    const ByteVector secret = makeKey();
    auto chip = std::make_shared<DESFireEV2Chip>();
    EV2AuthenticationCard card(secret);
    card.setChip(chip);
    auto key = std::make_shared<DESFireKey>(secret);
    key->setKeyType(DF_KEY_AES);
    card.authenticateEV2First(1, key);

    auto actual = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    DESFireEV2Crypto expected;
    expected.generateSessionKey(secret, card.rnda, makeRndB());
    EXPECT_EQ(expected.d_sessionKey, actual->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, actual->d_macSessionKey);
}


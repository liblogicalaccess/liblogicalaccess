#include <gtest/gtest.h>

#include "desfire_test_cards.hpp"

#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav3chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2keystorage.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/myexception.hpp>

using namespace logicalaccess;

namespace
{
class ReplacingStorageDiversification : public NXPAV2KeyDiversification
{
  public:
    void initDiversification(ByteVector, unsigned int, std::shared_ptr<Key> key,
                             unsigned char, ByteVector &input) override
    {
        key->setKeyStorage(std::make_shared<SAMKeyStorage>());
        input.clear();
    }
};

class SimulatedSAMNativeCommands : public SAMAV2ISO7816Commands
{
  public:
    explicit SimulatedSAMNativeCommands(std::size_t sessionLength)
        : sessionLength_(sessionLength) {}

    ByteVector transmit(ByteVector command, bool first, bool last, bool secure) override
    {
        commands.push_back(command);
        if (commands.size() == 1)
        {
            if (!first || last || !secure || command.size() < 7 || command[1] != 0x0a)
                throw std::runtime_error("Unexpected SAM authentication P1");
            ByteVector response(32, 0x5a);
            response.push_back(0x90);
            response.push_back(0xaf);
            return response;
        }
        if (commands.size() != 2 || first || !last || !secure ||
            command.size() < 5 || command[1] != 0x0a)
            throw std::runtime_error("Unexpected SAM authentication P2");
        return {0x90, 0x00};
    }

    ByteVector dumpSessionKey() override
    {
        return sessionData.empty() ? ByteVector(sessionLength_, 0x42) : sessionData;
    }
    std::vector<ByteVector> commands;
    ByteVector sessionData;

  private:
    std::size_t sessionLength_;
};

class SAMNativeCard : public DESFireEV1ISO7816Commands
{
  public:
    explicit SAMNativeCard(std::uint8_t instruction) : instruction_(instruction) {}
    int frames = 0;

  protected:
    ISO7816Response transmit_plain(unsigned char instruction, const ByteVector &data,
                                  unsigned char, bool) override
    {
        ++frames;
        if (frames == 1 && instruction == instruction_ && data == ByteVector{1})
            return ISO7816Response(ByteVector(16, 0x33), 0x91, 0xaf);
        if (frames == 2 && instruction == DF_INS_ADDITIONAL_FRAME &&
            data == ByteVector(32, 0x5a))
            return ISO7816Response(ByteVector(16, 0x44), 0x91, 0x00);
        throw std::runtime_error("Unexpected card authentication frame");
    }

  private:
    std::uint8_t instruction_;
};

class SAMAV3EV2Card : public DESFireEV2ISO7816Commands
{
  public:
    int frames = 0;
  protected:
    ISO7816Response transmit_plain(unsigned char instruction, const ByteVector &data,
                                   unsigned char, bool) override
    {
        ++frames;
        if (frames == 1 && instruction == DFEV2_INS_AUTHENTICATE_EV2_FIRST &&
            data == ByteVector{3, 0})
            return ISO7816Response(ByteVector(16, 0x33), 0x91, 0xaf);
        if (frames == 2 && instruction == DF_INS_ADDITIONAL_FRAME &&
            data == ByteVector(32, 0x5a))
            return ISO7816Response(ByteVector(16, 0x44), 0x91, 0x00);
        throw std::runtime_error("Unexpected EV2 SAM authentication frame");
    }
};

class SimulatedSAMAV2OfflineCommands : public SimulatedSAMNativeCommands
{
  public:
    SimulatedSAMAV2OfflineCommands() : SimulatedSAMNativeCommands(16) {}
    ByteVector dumpSecretKey(unsigned char slot, unsigned char, const ByteVector &) override
    {
        dumpedSlot = slot;
        return makeKey();
    }
    void activateOfflineKey(unsigned char slot, unsigned char, const ByteVector &input) override
    {
        activatedSlot = slot;
        diversification = input;
    }
    ByteVector decipherOfflineData(const ByteVector &data) override
    {
        return AESHelper::AESDecrypt(data, makeKey(), {});
    }
    ByteVector encipherOfflineData(const ByteVector &data) override
    {
        return AESHelper::AESEncrypt(data, makeKey(), {});
    }
    ByteVector cmacOffline(const ByteVector &data) override
    {
        return openssl::CMACCrypto::cmac(makeKey(), "aes", data, {});
    }
    unsigned char activatedSlot = 0;
    unsigned char dumpedSlot = 0;
    ByteVector diversification;
};

class SimulatedSAMStorageCommands : public SAMAV2ISO7816Commands
{
  public:
    ByteVector transmit(ByteVector, bool, bool, bool) override
    {
        ++piccCommands;
        throw std::runtime_error("Unexpected PICC-class SAM command");
    }
    void activateOfflineKey(unsigned char slot, unsigned char version,
                            const ByteVector &input) override
    {
        activatedSlot = slot;
        activatedVersion = version;
        EXPECT_TRUE(input.empty());
        ++activations;
    }
    void loadInitVector(ByteVector iv) override
    {
        loadedIVs.push_back(iv);
        currentIV = std::move(iv);
        if (failLoad)
            throw LibLogicalAccessException("Simulated IV failure");
    }
    ByteVector encipherOfflineData(const ByteVector &data) override
    {
        if (shortResult)
            return {};
        return AESHelper::AESEncrypt(data, makeKey(), currentIV);
    }
    ByteVector decipherOfflineData(const ByteVector &data) override
    {
        return AESHelper::AESDecrypt(data, makeKey(), currentIV);
    }
    unsigned char activatedSlot = 0;
    unsigned char activatedVersion = 0;
    int activations = 0;
    int piccCommands = 0;
    bool failLoad = false;
    bool shortResult = false;
    ByteVector currentIV;
    std::vector<ByteVector> loadedIVs;
};

class SAMIVResponseCommands : public SAMAV2ISO7816Commands
{
  public:
    ByteVector transmit(ByteVector, bool, bool, bool) override { return response; }
    ByteVector response;
};

class SAMAV2EV2Card : public DESFireEV2ISO7816Commands
{
  public:
    int frames = 0;
    ByteVector rnda;
  protected:
    ISO7816Response transmit_plain(unsigned char instruction, const ByteVector &data,
                                   unsigned char, bool) override
    {
        ++frames;
        if (frames == 1 && instruction == DFEV1_INS_AUTHENTICATE_AES && data == ByteVector{3})
            return ISO7816Response(ByteVector(16, 0x33), 0x91, 0xaf);
        if (frames == 2 && instruction == DF_INS_ADDITIONAL_FRAME && data == ByteVector(32, 0x5a))
            return ISO7816Response(ByteVector(16, 0x44), 0x91, 0x00);
        if (frames == 3 && instruction == DFEV2_INS_AUTHENTICATE_EV2_FIRST && data == ByteVector{3, 0})
            return ISO7816Response(AESHelper::AESEncrypt(makeRndB(), makeKey(), {}), 0x91, 0xaf);
        if (frames == 4 && instruction == DF_INS_ADDITIONAL_FRAME)
        {
            const auto clear = AESHelper::AESDecrypt(data, makeKey(), {});
            if (clear.size() != 32)
                throw std::runtime_error("Invalid EV2 challenge");
            rnda.assign(clear.begin(), clear.begin() + 16);
            auto rotated = makeRndB();
            std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
            if (!std::equal(rotated.begin(), rotated.end(), clear.begin() + 16))
                throw std::runtime_error("Invalid EV2 card challenge");
            rotated = rnda;
            std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
            ByteVector response = {1, 2, 3, 4};
            response.insert(response.end(), rotated.begin(), rotated.end());
            response.resize(32, 0);
            return ISO7816Response(AESHelper::AESEncrypt(response, makeKey(), {}), 0x91, 0);
        }
        throw std::runtime_error("Unexpected AV2 SAM authentication frame");
    }
};

class SimulatedSAMISOCommands : public SAMAV2ISO7816Commands
{
  public:
    ByteVector transmit(ByteVector command, bool first, bool last, bool secure) override
    {
        commands.push_back(command);
        if (commands.size() == 1)
        {
            if (!first || last || !secure || command.size() < 23 || command[1] != 0x8e)
                throw std::runtime_error("Unexpected SAM ISO authentication P1");
            if (malformedPart1)
                return {0x90};
            ByteVector challenge(16, 0x37);
            challenge.insert(challenge.end(), command.begin() + 7, command.begin() + 23);
            auto response = AESHelper::AESEncrypt(challenge, makeKey(), {});
            iv_.assign(response.end() - 16, response.end());
            response.insert(response.end(), 16, 0x24);
            response.push_back(0x90);
            response.push_back(0xaf);
            return response;
        }
        if (commands.size() != 2 || first || !last || !secure ||
            command.size() != 37 || command[1] != 0x8e)
            throw std::runtime_error("Unexpected SAM ISO authentication P2");
        const ByteVector encrypted(command.begin() + 5, command.end());
        const auto clear = AESHelper::AESDecrypt(encrypted, makeKey(), iv_);
        if (clear.size() != 32 || ByteVector(clear.begin() + 16, clear.end()) != ByteVector(16, 0x24))
            throw std::runtime_error("Invalid SAM ISO authentication response");
        if (malformedPart2)
            return {0x90, 0x01};
        if (part2WithData)
            return {0x42, 0x90, 0x00};
        return {0x90, 0x00};
    }

    ByteVector dumpSessionKey() override
    {
        return ev1SessionKey(ByteVector(16, 0x37), makeRndB());
    }

    std::vector<ByteVector> commands;
    bool malformedPart1 = false;
    bool malformedPart2 = false;
    bool part2WithData = false;

  private:
    ByteVector iv_;
};
} // namespace

TEST(DESFireEV2AuthenticationTest, SAMStorageUsesOfflineAESAndDiversification)
{
    for (const bool av3 : {false, true})
    {
        std::shared_ptr<SAMChip> chip = av3
            ? std::static_pointer_cast<SAMChip>(std::make_shared<SAMAV3Chip>())
            : std::static_pointer_cast<SAMChip>(std::make_shared<SAMAV2Chip>());
        auto commands = std::make_shared<SimulatedSAMStorageCommands>();
        chip->setCommands(commands);
        SAMKeyStorage description;
        description.setKeySlot(0x17);
        auto storage = std::make_shared<SAMAV2KeyStorage>(description, chip, 0x31);
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyStorage(storage);

        ByteVector data(272);
        for (size_t i = 0; i < data.size(); ++i)
            data[i] = static_cast<unsigned char>(i);
        ByteVector iv(16, 0x7a);
        const auto expected = AESHelper::AESEncrypt(data, makeKey(), iv);
        const auto ciphertext = storage->aesEncrypt(data, iv, key);
        EXPECT_EQ(expected, ciphertext);
        EXPECT_EQ(data, storage->aesDecrypt(ciphertext, iv, key));
        ASSERT_EQ(4U, commands->loadedIVs.size());
        EXPECT_EQ(iv, commands->loadedIVs[0]);
        EXPECT_EQ(ByteVector(ciphertext.begin() + 224, ciphertext.begin() + 240),
                  commands->loadedIVs[1]);
        EXPECT_EQ(iv, commands->loadedIVs[2]);
        EXPECT_EQ(commands->loadedIVs[1], commands->loadedIVs[3]);
        EXPECT_EQ(0x17, commands->activatedSlot);
        EXPECT_EQ(0x31, commands->activatedVersion);
        EXPECT_EQ(openssl::CMACCrypto::cmac(makeKey(), "aes", data, {}),
                  storage->aesCmac(data, key));

        auto reference = std::make_shared<DESFireKey>(makeKey());
        reference->setKeyType(DF_KEY_AES);
        auto method = std::make_shared<NXPAV2KeyDiversification>();
        const ByteVector input = {1, 2, 3, 4};
        const auto expectedDerived = method->getDiversifiedKey(reference, input);
        key->setKeyDiversification(method);
        auto copy = std::make_shared<DESFireKey>(*key);
        storage->diversifyKey(copy, input);
        EXPECT_EQ(expectedDerived, copy->getKeyStorage()->exportKeyData(copy));
        EXPECT_EQ(storage, key->getKeyStorage());

        EXPECT_THROW(storage->aesEncrypt(ByteVector(15), iv, key), LibLogicalAccessException);
        EXPECT_THROW(storage->aesEncrypt(ByteVector(16), ByteVector(8), key), LibLogicalAccessException);
        commands->failLoad = true;
        EXPECT_THROW(storage->aesEncrypt(ByteVector(16), iv, key), LibLogicalAccessException);
        commands->failLoad = false;
        commands->shortResult = true;
        EXPECT_THROW(storage->aesEncrypt(ByteVector(16), iv, key), LibLogicalAccessException);
    }
}

TEST(DESFireEV2AuthenticationTest, SAMRejectsInvalidIVResponsesAndOversizedOfflineData)
{
    SAMIVResponseCommands commands;
    for (const auto &response : {ByteVector{}, ByteVector{0x90}, ByteVector{0x69, 0x85}})
    {
        commands.response = response;
        EXPECT_THROW(commands.loadInitVector(ByteVector(16)), LibLogicalAccessException);
    }
    commands.response = {0x90, 0x00};
    EXPECT_NO_THROW(commands.loadInitVector(ByteVector(16)));
    EXPECT_THROW(commands.encipherOfflineData(ByteVector(256)), LibLogicalAccessException);
    EXPECT_THROW(commands.decipherOfflineData(ByteVector(256)), LibLogicalAccessException);
}

TEST(DESFireEV2AuthenticationTest, SAMOfflineCryptoAuthenticatesEV1AndEV2)
{
    for (const bool av3 : {false, true})
    {
        std::shared_ptr<SAMChip> sam = av3
            ? std::static_pointer_cast<SAMChip>(std::make_shared<SAMAV3Chip>())
            : std::static_pointer_cast<SAMChip>(std::make_shared<SAMAV2Chip>());
        auto samCommands = std::make_shared<SimulatedSAMStorageCommands>();
        sam->setCommands(samCommands);
        auto storage = std::make_shared<SAMKeyStorage>();
        storage->setKeySlot(0x17);
        storage->setUseOfflineCrypto(true);
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyVersion(0x31);
        key->setKeyStorage(storage);

        auto chip1 = std::make_shared<DESFireEV1Chip>();
        chip1->setHasRealUID(true);
        EV1NativeCard nativeCard(makeKey());
        nativeCard.setChip(chip1);
        nativeCard.setSAMChip(sam);
        nativeCard.authenticate(1, key);
        EXPECT_EQ(ev1SessionKey(nativeCard.rnda, makeRndB()), chip1->getCrypto()->d_sessionKey);
        EXPECT_EQ(2, nativeCard.frames);

        EV1ISOCard isoCard(makeKey());
        isoCard.setChip(chip1);
        isoCard.setSAMChip(sam);
        isoCard.iso_authenticate(1, key);
        EXPECT_EQ(ev1SessionKey(isoCard.simulator->rnda, makeRndB()), chip1->getCrypto()->d_sessionKey);
        EXPECT_EQ(3, isoCard.simulator->commands);

        auto chip2 = std::make_shared<DESFireEV2Chip>();
        chip2->setHasRealUID(true);
        EV2AuthenticationCard ev2Card(makeKey());
        ev2Card.setChip(chip2);
        ev2Card.setSAMChip(sam);
        ev2Card.authenticate(1, key);
        auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip2->getCrypto());
        DESFireEV2Crypto expected;
        expected.generateSessionKey(makeKey(), ev2Card.rnda, makeRndB());
        EXPECT_EQ(expected.d_sessionKey, crypto->d_sessionKey);
        EXPECT_EQ(expected.d_macSessionKey, crypto->d_macSessionKey);
        EXPECT_EQ(2, ev2Card.frames);
        EXPECT_GT(samCommands->activations, 0);
        EXPECT_EQ(0, samCommands->piccCommands);
        EXPECT_EQ(0x17, samCommands->activatedSlot);
        EXPECT_EQ(0x31, samCommands->activatedVersion);
        EXPECT_EQ(storage, key->getKeyStorage());
        EXPECT_EQ(storage, crypto->getKey(0, 1)->getKeyStorage());
    }
}

TEST(DESFireEV2AuthenticationTest, SAMOfflineCryptoSupportsDiversifiedAESAuthentication)
{
    auto sam = std::make_shared<SAMAV2Chip>();
    auto samCommands = std::make_shared<SimulatedSAMStorageCommands>();
    sam->setCommands(samCommands);
    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setUseOfflineCrypto(true);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    const ByteVector input = {1, 2, 3, 4};
    auto method = std::make_shared<NXPAV2KeyDiversification>(input);
    key->setKeyDiversification(method);
    auto reference = std::make_shared<DESFireKey>(makeKey());
    reference->setKeyType(DF_KEY_AES);
    const auto derived = method->getDiversifiedKey(reference, input);
    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    EV1NativeCard card(derived);
    card.setChip(chip);
    card.setSAMChip(sam);
    card.authenticate(1, key);
    EXPECT_EQ(ev1SessionKey(card.rnda, makeRndB()), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(2, samCommands->activations);
    EXPECT_EQ(0, samCommands->piccCommands);
    EXPECT_EQ(storage, key->getKeyStorage());
}

TEST(DESFireEV2AuthenticationTest, SAMOfflineCryptoPreservesExplicitlyBoundStorage)
{
    auto boundSAM = std::make_shared<SAMAV2Chip>();
    auto boundCommands = std::make_shared<SimulatedSAMStorageCommands>();
    boundSAM->setCommands(boundCommands);
    auto configuredSAM = std::make_shared<SAMAV3Chip>();
    auto configuredCommands = std::make_shared<SimulatedSAMStorageCommands>();
    configuredSAM->setCommands(configuredCommands);
    SAMKeyStorage description;
    description.setUseOfflineCrypto(true);
    auto storage = std::make_shared<SAMAV2KeyStorage>(description, boundSAM, 0x31);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyVersion(0x31);
    key->setKeyStorage(storage);

    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    EV1NativeCard boundCard(makeKey());
    boundCard.setChip(chip);
    boundCard.authenticate(1, key);
    EXPECT_GT(boundCommands->activations, 0);

    EV1NativeCard configuredCard(makeKey());
    configuredCard.setChip(chip);
    configuredCard.setSAMChip(configuredSAM);
    const int oldActivations = boundCommands->activations;
    configuredCard.authenticate(1, key);
    EXPECT_GT(boundCommands->activations, oldActivations);
    EXPECT_EQ(0, configuredCommands->activations);
    EXPECT_EQ(storage, key->getKeyStorage());
}

TEST(DESFireEV2AuthenticationTest, SAMOfflineCryptoRejectsInvalidConfigurationBeforeExchange)
{
    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    EV1NativeCard card(makeKey());
    card.setChip(chip);
    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setUseOfflineCrypto(true);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, card.frames);
    storage->setDumpKey(true);
    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, card.frames);
    storage->setDumpKey(false);
    key->setKeyType(DF_KEY_DES);
    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, card.frames);
    key->setKeyType(DF_KEY_AES256);
    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, card.frames);
}

TEST(DESFireEV2AuthenticationTest, SAMOfflineCryptoAuthenticatesDUOXFirstAndNonFirst)
{
    for (const bool first : {true, false})
    {
        auto sam = std::make_shared<SAMAV2Chip>();
        auto samCommands = std::make_shared<SimulatedSAMStorageCommands>();
        sam->setCommands(samCommands);
        auto storage = std::make_shared<SAMKeyStorage>();
        storage->setUseOfflineCrypto(true);
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyStorage(storage);
        auto chip = std::make_shared<DUOXChip>();
        auto crypto = std::dynamic_pointer_cast<DUOXCrypto>(chip->getCrypto());
        DUOXNonFirstCard card(makeKey());
        card.first = first;
        card.setChip(chip);
        card.setSAMChip(sam);
        crypto->initializeSecureMessagingState();
        crypto->setTI({5, 6, 7, 8});
        crypto->setCmdCtr(0x1234);
        crypto->d_auth_method = CM_DUOX;
        if (first)
            card.authenticateEV2First(1, key, false, {0x10, 0x20});
        else
            card.authenticateEV2NonFirst(1, key);
        const auto expected = crypto->deriveSessionKeys(makeKey(), card.rnda, makeRndB());
        EXPECT_EQ(expected.first, crypto->d_sessionKey);
        EXPECT_EQ(expected.second, crypto->d_macSessionKey);
        EXPECT_EQ(first ? 0 : 0x1234, crypto->getCmdCtr());
        EXPECT_EQ(2, card.frames);
        EXPECT_GT(samCommands->activations, 0);
        EXPECT_EQ(0, samCommands->piccCommands);
        EXPECT_EQ(storage, key->getKeyStorage());
    }
}

TEST(DESFireEV2AuthenticationTest, SAMNativeAuthenticationUsesSharedDispatch)
{
    for (const auto type : {DF_KEY_AES, DF_KEY_3K3DES})
    {
        const auto instruction = type == DF_KEY_AES ? DFEV1_INS_AUTHENTICATE_AES
                                                     : DFEV1_INS_AUTHENTICATE_ISO;
        const auto sessionLength = type == DF_KEY_AES ? 16U : 24U;
        auto samCommands = std::make_shared<SimulatedSAMNativeCommands>(sessionLength);
        auto sam = std::make_shared<SAMAV2Chip>();
        sam->setCommands(samCommands);
        auto storage = std::make_shared<SAMKeyStorage>();
        storage->setKeySlot(0x17);
        storage->setDumpKey(type == DF_KEY_3K3DES);
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(type);
        key->setKeyVersion(0x31);
        key->setKeyStorage(storage);

        auto chip = std::make_shared<DESFireEV1Chip>();
        SAMNativeCard card(instruction);
        card.setChip(chip);
        card.setSAMChip(sam);
        card.authenticate(1, key);

        ASSERT_EQ(2U, samCommands->commands.size());
        EXPECT_EQ(0x17, samCommands->commands[0][5]);
        EXPECT_EQ(0x31, samCommands->commands[0][6]);
        EXPECT_EQ(2, card.frames);
        EXPECT_EQ(ByteVector(sessionLength, 0x42), chip->getCrypto()->d_sessionKey);
        EXPECT_EQ(CM_EV1, chip->getCrypto()->d_auth_method);
        EXPECT_EQ(8, chip->getCrypto()->d_mac_size);
    }
}

TEST(DESFireEV2AuthenticationTest, SAMDumpKeyUsesSoftwareAuthentication)
{
    auto samCommands = std::make_shared<SimulatedSAMAV2OfflineCommands>();
    auto sam = std::make_shared<SAMAV2Chip>();
    sam->setCommands(samCommands);
    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setKeySlot(0x17);
    storage->setDumpKey(true);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    const auto originalData = key->getData();
    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    EV1NativeCard card(makeKey());
    card.setChip(chip);
    card.setSAMChip(sam);

    card.authenticate(1, key);

    EXPECT_EQ(0x17, samCommands->dumpedSlot);
    EXPECT_TRUE(samCommands->commands.empty());
    EXPECT_EQ(ev1SessionKey(card.rnda, makeRndB()), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(storage, key->getKeyStorage());
    EXPECT_EQ(originalData, key->getData());
}

TEST(DESFireEV2AuthenticationTest, SAMAdapterRejectsChangedStorageBeforeExchange)
{
    auto storage = std::make_shared<SAMKeyStorage>();
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    key->setKeyDiversification(std::make_shared<ReplacingStorageDiversification>());
    auto chip = std::make_shared<DESFireEV1Chip>();
    SAMNativeCard card(DFEV1_INS_AUTHENTICATE_AES);
    card.setChip(chip);
    card.setSAMChip(std::make_shared<SAMAV2Chip>());

    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
    EXPECT_EQ(0, card.frames);
    EXPECT_EQ(storage, key->getKeyStorage());
    EXPECT_TRUE(chip->getCrypto()->d_sessionKey.empty());
}

TEST(DESFireEV2AuthenticationTest, SAMISOAuthenticationUsesSharedDispatch)
{
    const ByteVector input = {1, 2, 3, 4};
    auto samCommands = std::make_shared<SimulatedSAMISOCommands>();
    samCommands->part2WithData = true;
    auto sam = std::make_shared<SAMAV2Chip>();
    sam->setCommands(samCommands);
    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setKeySlot(0x17);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyVersion(0x31);
    key->setKeyStorage(storage);
    key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>(input));

    auto chip = std::make_shared<DESFireEV1Chip>();
    EV1ISOCard card(makeKey());
    card.setChip(chip);
    card.setSAMChip(sam);
    card.iso_authenticate(1, key);

    ASSERT_EQ(2U, samCommands->commands.size());
    EXPECT_EQ(0x11, samCommands->commands[0][2]);
    EXPECT_EQ(0x17, samCommands->commands[0][5]);
    EXPECT_EQ(0x31, samCommands->commands[0][6]);
    EXPECT_EQ(3, card.simulator->commands);
    EXPECT_EQ(ev1SessionKey(card.simulator->rnda, makeRndB()), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(CM_EV1_ISO, chip->getCrypto()->d_auth_method);
}

TEST(DESFireEV2AuthenticationTest, SAMISOAuthenticationRejectsMalformedResponses)
{
    for (const bool first : {true, false})
    {
        auto samCommands = std::make_shared<SimulatedSAMISOCommands>();
        samCommands->malformedPart1 = first;
        samCommands->malformedPart2 = !first;
        auto sam = std::make_shared<SAMAV2Chip>();
        sam->setCommands(samCommands);
        auto key = std::make_shared<DESFireKey>();
        key->setKeyType(DF_KEY_AES);
        key->setKeyStorage(std::make_shared<SAMKeyStorage>());
        key->setKeyDiversification(
            std::make_shared<NXPAV2KeyDiversification>(ByteVector{1, 2, 3, 4}));

        auto chip = std::make_shared<DESFireEV1Chip>();
        EV1ISOCard card(makeKey());
        card.setChip(chip);
        card.setSAMChip(sam);
        chip->getCrypto()->d_sessionKey = ByteVector(16, 0x55);
        EXPECT_THROW(card.iso_authenticate(1, key), CardException);
        EXPECT_TRUE(chip->getCrypto()->d_sessionKey.empty());
        EXPECT_EQ(CM_LEGACY, chip->getCrypto()->d_auth_method);
    }
}

TEST(DESFireEV2AuthenticationTest, SAMAV3AuthenticatesEV2ThroughAdapter)
{
    auto samCommands = std::make_shared<SimulatedSAMNativeCommands>(38);
    samCommands->sessionData = ByteVector(16, 0x11);
    samCommands->sessionData.insert(samCommands->sessionData.end(), 16, 0x22);
    samCommands->sessionData.insert(samCommands->sessionData.end(), {1, 2, 3, 4, 0, 0});
    auto sam = std::make_shared<SAMAV3Chip>();
    sam->setCommands(samCommands);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(std::make_shared<SAMKeyStorage>());
    auto chip = std::make_shared<DESFireEV2Chip>();
    chip->setHasRealUID(true);
    SAMAV3EV2Card card;
    card.setChip(chip);
    card.setSAMChip(sam);

    card.authenticateEV2First(3, key);

    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    EXPECT_EQ(2, card.frames);
    ASSERT_EQ(2U, samCommands->commands.size());
    EXPECT_EQ(0x80, samCommands->commands[0][2] & 0x80);
    EXPECT_EQ(ByteVector(16, 0x11), crypto->d_sessionKey);
    EXPECT_EQ(ByteVector(16, 0x22), crypto->d_macSessionKey);
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), crypto->getTI());
    EXPECT_EQ(CM_EV2, crypto->d_auth_method);
    EXPECT_EQ(3, crypto->d_currentKeyNo);

    card.frames = 0;
    samCommands->commands.clear();
    card.authenticate(3, key);
    EXPECT_EQ(2, card.frames);
    EXPECT_EQ(ByteVector(16, 0x11), crypto->d_sessionKey);
    EXPECT_EQ(ByteVector(16, 0x22), crypto->d_macSessionKey);
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), crypto->getTI());

    card.setSAMChip(nullptr);
    EXPECT_THROW(card.authenticateEV2First(3, key), LibLogicalAccessException);
    EXPECT_TRUE(crypto->d_sessionKey.empty());
    EXPECT_TRUE(crypto->d_macSessionKey.empty());
    EXPECT_TRUE(crypto->getTI().empty());
    EXPECT_EQ(CM_LEGACY, crypto->d_auth_method);
}

TEST(DESFireEV2AuthenticationTest, SAMAV2AuthenticatesEV2ThroughAdapter)
{
    auto samCommands = std::make_shared<SimulatedSAMAV2OfflineCommands>();
    auto sam = std::make_shared<SAMAV2Chip>();
    sam->setCommands(samCommands);
    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setKeySlot(0x17);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyStorage(storage);
    key->setKeyDiversification(
        std::make_shared<NXPAV2KeyDiversification>(ByteVector{1, 2, 3, 4}));
    auto chip = std::make_shared<DESFireEV2Chip>();
    chip->setHasRealUID(true);
    SAMAV2EV2Card card;
    card.setChip(chip);
    card.setSAMChip(sam);

    card.authenticateEV2First(3, key);

    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(chip->getCrypto());
    DESFireEV2Crypto expected;
    expected.generateSessionKey(makeKey(), card.rnda, makeRndB());
    EXPECT_EQ(4, card.frames);
    EXPECT_EQ(2U, samCommands->commands.size());
    EXPECT_EQ(0x17, samCommands->activatedSlot);
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), samCommands->diversification);
    EXPECT_EQ(expected.d_sessionKey, crypto->d_sessionKey);
    EXPECT_EQ(expected.d_macSessionKey, crypto->d_macSessionKey);
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), crypto->getTI());
    EXPECT_EQ(CM_EV2, crypto->d_auth_method);
}


#include <gtest/gtest.h>

#include "desfire_test_cards.hpp"

#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav3chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2keystorage.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunitconfiguration.hpp>

#include <boost/property_tree/ptree.hpp>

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

namespace
{
/// SAM that records how it is unlocked.
class UnlockableSAMCommands : public SimulatedSAMStorageCommands
{
  public:
    void lockUnlock(std::shared_ptr<DESFireKey>, SAMLockUnlock state, unsigned char keyNo,
                    unsigned char, unsigned char) override
    {
        states.push_back(state);
        lastKeyNo = keyNo;
        if (failures-- > 0)
            throw CardException("Simulated unlock failure", error);
    }
    void selectApplication(ByteVector) override { ++selections; }

    std::vector<SAMLockUnlock> states;
    unsigned char lastKeyNo       = 0;
    int failures                  = 0;
    int selections                = 0;
    CardException::ErrorType error = CardException::WRONG_P1_P2;
};

/// Reader that holds a SAM. A new chip is given at each connection.
class SAMReader : public ISO7816ReaderUnit
{
  public:
    SAMReader()
        : ISO7816ReaderUnit("Test")
    {
        d_readerUnitConfig = std::make_shared<ISO7816ReaderUnitConfiguration>();
    }
    std::string getName() const override { return "SAM reader"; }
    bool waitInsertion(unsigned int) override { return inserted; }
    bool connect() override
    {
        ++connections;
        chip = std::make_shared<SAMAV2Chip>();
        chip->setCommands(commands);
        return true;
    }
    void disconnect() override { chip.reset(); }
    std::shared_ptr<Chip> getSingleChip() override { return chip; }

    std::shared_ptr<UnlockableSAMCommands> commands = std::make_shared<UnlockableSAMCommands>();
    std::shared_ptr<SAMAV2Chip> chip;
    bool inserted   = true;
    int connections = 0;
};

std::shared_ptr<SAMKeyStorageContext> makeSAMContext(std::shared_ptr<SAMReader> samReader,
                                                     const std::string &type = "SAM_AV2",
                                                     const std::string &name = "")
{
    auto context = std::make_shared<SAMKeyStorageContext>(name);
    context->setSAMType(type);
    context->setCheckSAMReaderIsAvailable(false);
    context->setSAMUnlockKey(std::make_shared<DESFireKey>(), 3);
    context->setSAMReaderUnit(samReader);
    return context;
}

/// Reader of contactless cards, that uses SAMs.
class CardReader : public ISO7816ReaderUnit
{
  public:
    explicit CardReader(const std::vector<std::shared_ptr<SAMKeyStorageContext>> &sams)
        : ISO7816ReaderUnit("Test")
    {
        d_readerUnitConfig = std::make_shared<ISO7816ReaderUnitConfiguration>();
        for (const auto &sam : sams)
            contexts()->add(sam);
    }
    explicit CardReader(std::shared_ptr<SAMReader> samReader)
        : CardReader({makeSAMContext(samReader)})
    {
    }
    std::shared_ptr<KeyStorageContextRegistry> contexts() const
    {
        return getConfiguration()->getKeyStorageContexts();
    }
};

std::shared_ptr<DESFireKey> makeOfflineSAMKey()
{
    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setUseOfflineCrypto(true);
    storage->setKeySlot(5);
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyVersion(0x31);
    key->setKeyStorage(storage);
    return key;
}
}

TEST(SAMKeyStorageContextTest, ReaderConnectsUnlocksAndDisconnectsTheSAM)
{
    const auto samReader = std::make_shared<SAMReader>();
    const auto reader    = std::make_shared<CardReader>(samReader);
    ASSERT_TRUE(reader->connectToReader());
    EXPECT_EQ(samReader->chip, reader->getSAMChip());
    EXPECT_EQ(samReader, reader->getSAMReaderUnit());
    EXPECT_EQ(std::vector<SAMLockUnlock>{Unlock}, samReader->commands->states);
    EXPECT_EQ(3, samReader->commands->lastKeyNo);
    // The SAM reader uses the same settings when it reconnects.
    EXPECT_TRUE(samReader->reconnect(0));
    EXPECT_EQ(2U, samReader->commands->states.size());
    EXPECT_EQ(3, samReader->commands->lastKeyNo);

    reader->disconnectFromReader();
    EXPECT_EQ(nullptr, reader->getSAMChip());
    EXPECT_EQ(samReader, reader->getSAMReaderUnit());

    ASSERT_TRUE(reader->connectToReader());
    EXPECT_EQ(samReader->chip, reader->getSAMChip());
    EXPECT_EQ(2, samReader->connections);
}

TEST(SAMKeyStorageContextTest, AlreadyUnlockedSAMIsLockedFirst)
{
    const auto samReader           = std::make_shared<SAMReader>();
    samReader->commands->failures = 1;
    CardReader reader(samReader);
    reader.connectToReader();
    EXPECT_EQ((std::vector<SAMLockUnlock>{Unlock, LockWithoutSpecifyingKey, Unlock}),
              samReader->commands->states);
}

TEST(SAMKeyStorageContextTest, SAMFailuresMakeTheReaderConnectionFail)
{
    auto samReader                = std::make_shared<SAMReader>();
    samReader->commands->failures = 1;
    samReader->commands->error    = CardException::SECURITY_STATUS;
    CardReader locked(samReader);
    EXPECT_THROW(locked.connectToReader(), LibLogicalAccessException);
    EXPECT_EQ(nullptr, locked.getSAMChip());
    EXPECT_EQ(nullptr, locked.getSAMReaderUnit());

    samReader           = std::make_shared<SAMReader>();
    samReader->inserted = false;
    CardReader empty(samReader);
    EXPECT_THROW(empty.connectToReader(), LibLogicalAccessException);

    CardReader otherType({makeSAMContext(std::make_shared<SAMReader>(), "SAM_AV3")});
    EXPECT_THROW(otherType.connectToReader(), LibLogicalAccessException);

    // Unless the SAM is not required.
    const auto optional = makeSAMContext(std::make_shared<SAMReader>(), "SAM_AV3");
    optional->setRequired(false);
    CardReader tolerant({optional});
    EXPECT_TRUE(tolerant.connectToReader());
    EXPECT_EQ(nullptr, tolerant.getSAMChip());

    CardReader unused({makeSAMContext(std::make_shared<SAMReader>(), "SAM_NONE")});
    EXPECT_TRUE(unused.connectToReader());
    EXPECT_EQ(nullptr, unused.getSAMChip());
}

TEST(SAMKeyStorageContextTest, EveryContextIsClosedIfARequiredOneFails)
{
    const auto working = makeSAMContext(std::make_shared<SAMReader>(), "SAM_AV2", "working");
    const auto failing = makeSAMContext(std::make_shared<SAMReader>(), "SAM_AV3", "failing");
    CardReader reader({working, failing});
    EXPECT_THROW(reader.connectToReader(), LibLogicalAccessException);
    EXPECT_FALSE(working->isOpen());
}

TEST(SAMKeyStorageContextTest, ReaderSettersWithoutConfiguredSAM)
{
    CardReader reader(std::vector<std::shared_ptr<SAMKeyStorageContext>>{});
    reader.setSAMChip(nullptr);
    reader.setSAMReaderUnit(nullptr);
    EXPECT_TRUE(reader.contexts()->getContexts().empty());
    const auto sam = std::make_shared<SAMAV2Chip>();
    reader.setSAMChip(sam);
    EXPECT_TRUE(reader.connectToReader());
    EXPECT_EQ(sam, reader.getSAMChip());
}

TEST(SAMKeyStorageContextTest, EachKeyUsesItsSAM)
{
    const auto samReaderA = std::make_shared<SAMReader>();
    const auto samReaderB = std::make_shared<SAMReader>();
    CardReader reader({makeSAMContext(samReaderA), makeSAMContext(samReaderB, "SAM_AV2", "b")});
    reader.connectToReader();
    EXPECT_EQ(samReaderA->chip, reader.getSAMChip());

    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    chip->setKeyStorageContextProvider(reader.contexts());
    EV1NativeCard card(makeKey());
    card.setChip(chip);
    EXPECT_EQ(samReaderB->chip, card.getSAMChip("b"));
    EXPECT_EQ(nullptr, card.getSAMChip("c"));

    const auto key     = makeOfflineSAMKey();
    const auto storage = std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage());
    storage->setContextName("b");
    card.authenticate(1, key);
    EXPECT_EQ(0, samReaderA->commands->activations);
    EXPECT_GT(samReaderB->commands->activations, 0);

    // setSAMChip() replaces the SAM without a name only.
    card.setSAMChip(nullptr);
    EXPECT_EQ(nullptr, card.getSAMChip());
    EXPECT_EQ(samReaderB->chip, card.getSAMChip("b"));

    // ChangeKey cannot use two SAMs.
    const auto newKey = makeOfflineSAMKey();
    card.setSAMChip(samReaderA->chip);
    const int frames = card.frames;
    EXPECT_THROW(card.changeKey(1, newKey), LibLogicalAccessException);
    EXPECT_EQ(frames, card.frames);

    storage->setContextName("c");
    EXPECT_THROW(card.authenticate(1, key), LibLogicalAccessException);
}

TEST(SAMKeyStorageContextTest, KeysThatAreNotDESFireKeysUseTheSAM)
{
    const auto samReader = std::make_shared<SAMReader>();
    CardReader reader({makeSAMContext(samReader)});
    reader.connectToReader();

    auto storage = std::make_shared<SAMKeyStorage>();
    storage->setKeySlot(0x17);
    storage->setKeyVersion(0x25);
    storage->setUseOfflineCrypto(true);
    auto key = std::make_shared<AES128Key>();
    key->setKeyStorage(storage);
    const auto bound = bindKeyStorage(
        key, std::shared_ptr<KeyStorageContextProvider>(reader.contexts()));

    const ByteVector data(16, 0x42);
    EXPECT_EQ(AESHelper::AESEncrypt(data, makeKey(), ByteVector(16)),
              bound->getKeyStorage()->aesEncrypt(data, ByteVector(16), bound));
    EXPECT_EQ(0x17, samReader->commands->activatedSlot);
    EXPECT_EQ(0x25, samReader->commands->activatedVersion);
}

TEST(SAMKeyStorageContextTest, CardsUseTheCurrentSAMOfTheReader)
{
    const auto samReader = std::make_shared<SAMReader>();
    CardReader reader(samReader);
    reader.connectToReader();

    const auto key = makeOfflineSAMKey();
    auto chip      = std::make_shared<DESFireEV1Chip>();
    chip->setHasRealUID(true);
    chip->setKeyStorageContextProvider(reader.contexts());
    EV1NativeCard card(makeKey());
    card.setChip(chip);
    EXPECT_EQ(samReader->chip, card.getSAMChip());
    card.authenticate(1, key);
    EXPECT_EQ(ev1SessionKey(card.rnda, makeRndB()), chip->getCrypto()->d_sessionKey);
    EXPECT_EQ(5, samReader->commands->activatedSlot);
    EXPECT_EQ(0x31, samReader->commands->activatedVersion);

    // The key kept by the crypto must not keep the previous SAM.
    const auto oldCommands  = samReader->commands;
    const int oldActivations = oldCommands->activations;
    samReader->commands     = std::make_shared<UnlockableSAMCommands>();
    reader.reloadReaderConfiguration();
    EXPECT_EQ(samReader->chip, card.getSAMChip());
    card.frames = 0;
    card.authenticateAES(1);
    EXPECT_EQ(oldActivations, oldCommands->activations);
    EXPECT_GT(samReader->commands->activations, 0);

    reader.disconnectFromReader();
    EXPECT_EQ(nullptr, card.getSAMChip());
    card.frames = 0;
    EXPECT_THROW(card.authenticateAES(1), LibLogicalAccessException);
    EXPECT_EQ(0, card.frames);
}

TEST(SAMKeyStorageContextTest, SetSAMChipOnlyAffectsItsCommands)
{
    CardReader reader(std::make_shared<SAMReader>());
    reader.connectToReader();
    auto chip = std::make_shared<DESFireEV1Chip>();
    chip->setKeyStorageContextProvider(reader.contexts());
    EV1NativeCard first(makeKey()), second(makeKey());
    first.setChip(chip);
    second.setChip(chip);

    const auto other = std::make_shared<SAMAV3Chip>();
    first.setSAMChip(other);
    EXPECT_EQ(other, first.getSAMChip());
    EXPECT_EQ(reader.getSAMChip(), second.getSAMChip());
    first.setSAMChip(nullptr);
    EXPECT_EQ(nullptr, first.getSAMChip());
    EXPECT_NE(nullptr, reader.getSAMChip());
}

TEST(SAMKeyStorageContextTest, SAMContextWithoutReader)
{
    const auto sam = std::make_shared<SAMAV2Chip>();
    sam->setCommands(std::make_shared<SimulatedSAMStorageCommands>());
    const auto context = std::make_shared<SAMKeyStorageContext>();
    const auto registry = std::make_shared<KeyStorageContextRegistry>();
    registry->add(context);
    const std::shared_ptr<KeyStorageContextProvider> provider = registry;

    const auto key = makeOfflineSAMKey();
    EXPECT_THROW(bindKeyStorage(key, provider), LibLogicalAccessException);
    context->setSAMChip(sam);
    const auto bound = bindKeyStorage(key, provider);
    const ByteVector iv(16, 0), plain(32, 0x42);
    EXPECT_EQ(AESHelper::AESEncrypt(plain, makeKey(), iv),
              bound->getKeyStorage()->aesEncrypt(plain, iv, bound));

    // Other uses of the SAM do not need to change the key.
    std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage())->setUseOfflineCrypto(false);
    EXPECT_EQ(key, bindKeyStorage(key, provider));
}

namespace
{
std::shared_ptr<PCSCReaderUnit> makePCSCReader()
{
    // A reader does not keep its provider alive.
    static const auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
    auto reader                = std::make_shared<PCSCReaderUnit>("");
    reader->setReaderProvider(provider);
    return reader;
}

std::shared_ptr<SAMKeyStorageContext> getSAMContext(ReaderUnit &reader, const std::string &name = "")
{
    return std::dynamic_pointer_cast<SAMKeyStorageContext>(
        reader.getConfiguration()->getKeyStorageContexts()->getKeyStorageContext(KST_SAM, name));
}

void expectCustomSettings(const SAMKeyStorageContext &context)
{
    EXPECT_EQ("SAM_AV3", context.getSAMType());
    EXPECT_EQ("SAM reader", context.getSAMReaderName());
    EXPECT_EQ(3, context.getSAMUnlockKeyNo());
    ASSERT_TRUE(context.getSAMUnlockKey());
    EXPECT_EQ(makeKey(), context.getSAMUnlockKey()->getData());
    EXPECT_EQ(0x31, context.getSAMUnlockKey()->getKeyVersion());
    EXPECT_FALSE(context.getCheckSAMReaderIsAvailable());
    EXPECT_FALSE(context.getAutoConnectToSAMReader());
    EXPECT_TRUE(context.getUseSAMAuthenticateHost());
}

std::shared_ptr<DESFireKey> makeUnlockKey()
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setKeyVersion(0x31);
    key->setData(makeKey());
    return key;
}

/// Replace the SAM settings of a saved PC/SC reader by the ones that old versions wrote.
void setOldSettings(boost::property_tree::ptree &reader, const std::string &type,
                    const std::string &name, const std::shared_ptr<DESFireKey> &key)
{
    reader.erase("KeyStorageContexts");
    auto &node = reader.get_child("PCSCReaderUnitConfiguration");
    node.put("SAMType", type);
    node.put("SAMReaderName", name);
    boost::property_tree::ptree keyNode;
    keyNode.put("KeyNo", key ? 3 : 0);
    if (key)
        key->serialize(keyNode);
    node.put_child("SAMKey", keyNode);
    node.put("CheckSAMReaderIsAvailable", !key);
    node.put("AutoConnectToSAMReader", !key);
    node.put("UseSAMAuthenticateHost", static_cast<bool>(key));
}
}

TEST(SAMKeyStorageContextTest, SettingsAreSavedWithTheOtherContexts)
{
    const auto reader = makePCSCReader();
    for (const std::string name : {"", "b"})
    {
        const auto context = std::make_shared<SAMKeyStorageContext>(name);
        context->setSAMType("SAM_AV3");
        context->setSAMReaderName("SAM reader");
        context->setSAMUnlockKey(makeUnlockKey(), 3);
        context->setCheckSAMReaderIsAvailable(false);
        context->setAutoConnectToSAMReader(false);
        context->setUseSAMAuthenticateHost(true);
        context->setRequired(name.empty());
        reader->getConfiguration()->getKeyStorageContexts()->add(context);
    }
    boost::property_tree::ptree tree;
    reader->serialize(tree);
    auto &node = tree.get_child(reader->getDefaultXmlNodeName());
    EXPECT_FALSE(node.get_child("PCSCReaderUnitConfiguration").get_child_optional("SAMType"));

    const auto loaded = makePCSCReader();
    loaded->unSerialize(node);
    for (const std::string name : {"", "b"})
    {
        const auto context = getSAMContext(*loaded, name);
        ASSERT_TRUE(context);
        EXPECT_EQ(name.empty(), context->isRequired());
        expectCustomSettings(*context);
    }
}

TEST(SAMKeyStorageContextTest, OldReaderConfigurationsAreLoaded)
{
    boost::property_tree::ptree tree;
    makePCSCReader()->serialize(tree);
    auto &node = tree.get_child(makePCSCReader()->getDefaultXmlNodeName());

    setOldSettings(node, "SAM_AV3", "SAM reader", makeUnlockKey());
    const auto reader = makePCSCReader();
    reader->unSerialize(node);
    auto context = getSAMContext(*reader);
    ASSERT_TRUE(context);
    EXPECT_TRUE(context->isRequired());
    expectCustomSettings(*context);

    // Saved with the new format only.
    boost::property_tree::ptree saved;
    reader->serialize(saved);
    auto &savedNode = saved.get_child(reader->getDefaultXmlNodeName());
    EXPECT_FALSE(savedNode.get_child("PCSCReaderUnitConfiguration").get_child_optional("SAMType"));
    const auto again = makePCSCReader();
    again->unSerialize(savedNode);
    ASSERT_TRUE(getSAMContext(*again));
    expectCustomSettings(*getSAMContext(*again));

    // Oldest files do not have this setting.
    node.get_child("PCSCReaderUnitConfiguration").erase("UseSAMAuthenticateHost");
    reader->unSerialize(node);
    ASSERT_TRUE(getSAMContext(*reader));
    EXPECT_FALSE(getSAMContext(*reader)->getUseSAMAuthenticateHost());

    // The settings of a disabled SAM are kept.
    setOldSettings(node, "SAM_NONE", "SAM reader", makeUnlockKey());
    reader->unSerialize(node);
    ASSERT_TRUE(getSAMContext(*reader));
    EXPECT_EQ("SAM_NONE", getSAMContext(*reader)->getSAMType());

    // The default settings do not use a SAM.
    setOldSettings(node, "SAM_NONE", "", nullptr);
    reader->unSerialize(node);
    EXPECT_TRUE(reader->getConfiguration()->getKeyStorageContexts()->getContexts().empty());
}

TEST(SAMKeyStorageContextTest, KeysSaveTheNameOfTheirContext)
{
    SAMKeyStorage storage;
    storage.setContextName("b");
    boost::property_tree::ptree tree;
    storage.serialize(tree);
    auto &node = tree.get_child(storage.getDefaultXmlNodeName());
    SAMKeyStorage loaded;
    loaded.unSerialize(node);
    EXPECT_EQ("b", loaded.getContextName());
    node.erase("ContextName");
    loaded.unSerialize(node);
    EXPECT_EQ("", loaded.getContextName());
}

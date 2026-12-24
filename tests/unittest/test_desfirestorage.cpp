/**
 * Tests of the DESFire storage service on a simulated EV1 card with a random UID.
 */

#include <gtest/gtest.h>

#include "desfire_test_helpers.hpp"

#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireaccessinfo.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1location.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirestoragecardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp>
#include <logicalaccess/services/accesscontrol/formats/wiegand26format.hpp>

#include <boost/property_tree/ptree.hpp>

#include <map>
#include <set>

using namespace logicalaccess;

namespace
{
const ByteVector RANDOM_UID = {0x08, 0x11, 0x22, 0x33};
const ByteVector REAL_UID   = {0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
constexpr unsigned int AID  = 0x112233;
constexpr unsigned char READ_KEYNO  = 1;
constexpr unsigned char WRITE_KEYNO = 2;
constexpr unsigned char UID_KEYNO   = 3;

std::shared_ptr<DESFireKey> aesKey(unsigned char value, bool diversified = false)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setData(ByteVector(16, value));
    if (diversified)
        key->setKeyDiversification(std::make_shared<NXPAV2KeyDiversification>());
    return key;
}

/** The key on the card, diversified with its real UID. */
ByteVector cardSecret(unsigned int aid, unsigned char keyno, std::shared_ptr<DESFireKey> key)
{
    const auto diversification = key->getKeyDiversification();
    if (!diversification)
        return key->getData();
    ByteVector input;
    diversification->initDiversification(REAL_UID, aid, key, keyno, input);
    return diversification->getDiversifiedKey(key, input);
}

/** The AES authentication is the real one: it fails with another key. */
class RandomUIDCard : public DESFireEV1ISO7816Commands
{
  public:
    std::map<unsigned int, std::map<unsigned char, ByteVector>> keys;
    std::vector<std::pair<unsigned int, int>> authentications; // -1: refused
    std::set<unsigned char> files;
    int uidReads = 0;
    unsigned char maxNbKeys = 0;
    ByteVector content;

    using DESFireEV1ISO7816Commands::selectApplication;
    void selectApplication(unsigned int aid) override
    {
        authenticated_ = false;
        if (keys.find(aid) == keys.end())
            throw CardException("Application not found");
        getDESFireChip()->getCrypto()->selectApplication(aid);
    }
    ByteVector getCardUID() override
    {
        requireAuthentication();
        ++uidReads;
        return REAL_UID;
    }
    std::vector<unsigned int> getApplicationIDs() override
    {
        std::vector<unsigned int> aids;
        for (const auto &application : keys)
            if (application.first != 0)
                aids.push_back(application.first);
        return aids;
    }
    using DESFireEV1ISO7816Commands::createApplication;
    void createApplication(std::shared_ptr<DESFireLocation> location, DESFireKeySettings,
                           unsigned char nbKeys) override
    {
        requireAuthentication();
        maxNbKeys = nbKeys;
        for (unsigned char i = 0; i < nbKeys; ++i)
            keys[location->aid][i] = ByteVector(16, 0);
        getDESFireChip()->getCrypto()->createApplication(location->aid, 1, nbKeys, DF_KEY_AES);
    }
    using DESFireEV1ISO7816Commands::getKeySettings;
    void getKeySettings(DESFireKeySettings &settings, unsigned char &nbKeys) override
    {
        settings = KS_DEFAULT;
        nbKeys   = maxNbKeys;
    }
    ByteVector getFileIDs() override { return ByteVector(files.begin(), files.end()); }
    using DESFireEV1ISO7816Commands::createStdDataFile;
    void createStdDataFile(std::shared_ptr<DESFireLocation> location, const DESFireAccessRights &,
                           unsigned int) override
    {
        requireAuthentication();
        files.insert(location->file);
    }
    void deleteFile(unsigned char fileno) override
    {
        requireAuthentication();
        files.erase(fileno);
    }
    ByteVector readData(unsigned char, unsigned int, unsigned int length, EncryptionMode) override
    {
        requireAuthentication();
        return ByteVector(content.begin(), content.begin() + length);
    }
    void writeData(unsigned char, unsigned int, const ByteVector &data, EncryptionMode) override
    {
        requireAuthentication();
        content = data;
    }
    void changeKey(unsigned char keyno, std::shared_ptr<DESFireKey> key) override
    {
        requireAuthentication();
        const auto crypto  = getDESFireChip()->getCrypto();
        const auto aid     = crypto->d_currentAid;
        const auto current = crypto->getKey(0, keyno);
        // The key type of an application cannot be changed.
        if (aid != 0 && key->getKeyType() != DF_KEY_AES)
            throw CardException("Wrong key type");
        // The current key is a part of the command.
        if (cardSecret(aid, keyno, current) != keys.at(aid).at(keyno))
            throw CardException("Wrong current key");
        keys[aid][keyno] = cardSecret(aid, keyno, key);
        crypto->setKey(aid, 0, keyno, key);
    }

  protected:
    ISO7816Response transmit_plain(unsigned char ins, const ByteVector &data, unsigned char,
                                   bool) override
    {
        const auto aid = getDESFireChip()->getCrypto()->d_currentAid;
        if (ins == DFEV1_INS_AUTHENTICATE_AES)
        {
            authenticated_ = false;
            keyno_         = data.at(0);
            secret_        = keys.at(aid).at(keyno_);
            challenge_     = AESHelper::AESEncrypt(makeRndB(), secret_, {});
            return ISO7816Response(challenge_, 0x91, 0xaf);
        }
        if (ins != DF_INS_ADDITIONAL_FRAME || data.size() != 32)
            throw std::runtime_error("Unexpected command");

        const auto clear = AESHelper::AESDecrypt(data, secret_, challenge_);
        ByteVector rndb  = makeRndB();
        std::rotate(rndb.begin(), rndb.begin() + 1, rndb.end());
        if (!std::equal(rndb.begin(), rndb.end(), clear.begin() + 16))
        {
            authentications.push_back({aid, -1});
            throw CardException("Authentication error");
        }
        authenticated_ = true;
        authentications.push_back({aid, keyno_});
        ByteVector rnda(clear.begin(), clear.begin() + 16);
        std::rotate(rnda.begin(), rnda.begin() + 1, rnda.end());
        return ISO7816Response(
            AESHelper::AESEncrypt(rnda, secret_, ByteVector(data.end() - 16, data.end())), 0x91, 0);
    }

  private:
    void requireAuthentication() const
    {
        if (!authenticated_)
            throw CardException("Not authenticated");
    }

    bool authenticated_ = false;
    unsigned char keyno_ = 0;
    ByteVector secret_;
    ByteVector challenge_;
};

class DESFireStorageTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        chip->setCommands(card);
        card->setChip(chip);
        chip->setChipIdentifier(RANDOM_UID);
        chip->getCrypto()->setIdentifier(RANDOM_UID);
        chip->setHasRealUID(false);

        location->aid           = AID;
        location->file          = 1;
        location->useEV1        = true;
        location->cryptoMethod  = DF_KEY_AES;
        location->securityLevel = CM_ENCRYPT;

        ai->masterCardKey        = aesKey(0x10);
        ai->masterApplicationKey = aesKey(0x20, true);
        ai->readKey              = aesKey(0x21, true);
        ai->readKeyno            = READ_KEYNO;
        ai->writeKey             = aesKey(0x22, true);
        ai->writeKeyno           = WRITE_KEYNO;
        ai->uidKey               = aesKey(0x23);
        ai->uidKeyno             = UID_KEYNO;

        card->keys[0][0] = cardSecret(0, 0, ai->masterCardKey);
    }

    void encodeCard()
    {
        card->keys[AID] = {{0, cardSecret(AID, 0, ai->masterApplicationKey)},
                           {READ_KEYNO, cardSecret(AID, READ_KEYNO, ai->readKey)},
                           {WRITE_KEYNO, cardSecret(AID, WRITE_KEYNO, ai->writeKey)},
                           {UID_KEYNO, cardSecret(AID, UID_KEYNO, ai->uidKey)}};
        card->files     = {1};
        card->content   = {1, 2, 3, 4};
    }

    bool refused() const
    {
        for (const auto &authentication : card->authentications)
            if (authentication.second == -1)
                return true;
        return false;
    }

    using Authentications = std::vector<std::pair<unsigned int, int>>;

    std::shared_ptr<DESFireEV1Chip> chip         = std::make_shared<DESFireEV1Chip>();
    std::shared_ptr<RandomUIDCard> card          = std::make_shared<RandomUIDCard>();
    std::shared_ptr<DESFireEV1Location> location = std::make_shared<DESFireEV1Location>();
    std::shared_ptr<DESFireAccessInfo> ai        = std::make_shared<DESFireAccessInfo>();
    DESFireStorageCardService service{chip};
};
} // namespace

TEST_F(DESFireStorageTest, ReadsWithTheUIDKeyFirst)
{
    encodeCard();
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), service.readData(location, ai, 4, CB_DEFAULT));
    EXPECT_EQ((Authentications{{AID, UID_KEYNO}, {AID, READ_KEYNO}}), card->authentications);
    EXPECT_EQ(REAL_UID, chip->getChipIdentifier());

    // The real UID is only read once.
    card->authentications.clear();
    service.readData(location, ai, 4, CB_DEFAULT);
    EXPECT_EQ((Authentications{{AID, READ_KEYNO}}), card->authentications);
    EXPECT_EQ(1, card->uidReads);
}

TEST_F(DESFireStorageTest, ReadFailsWithoutUIDKey)
{
    encodeCard();
    ai->uidKey = std::make_shared<DESFireKey>();
    EXPECT_THROW(service.readData(location, ai, 4, CB_DEFAULT), CardException);
    EXPECT_EQ((Authentications{{AID, -1}}), card->authentications);
}

TEST_F(DESFireStorageTest, WrongUIDKeyStopsBeforeTheReadKey)
{
    encodeCard();
    ai->uidKey = aesKey(0x99);
    EXPECT_THROW(service.readData(location, ai, 4, CB_DEFAULT), CardException);
    EXPECT_EQ((Authentications{{AID, -1}}), card->authentications);
}

TEST_F(DESFireStorageTest, UIDKeyIsNotUsedWithoutRandomUID)
{
    encodeCard();
    chip->setChipIdentifier(REAL_UID);
    chip->getCrypto()->setIdentifier(REAL_UID);
    chip->setHasRealUID(true);
    service.readData(location, ai, 4, CB_DEFAULT);
    EXPECT_EQ((Authentications{{AID, READ_KEYNO}}), card->authentications);
    EXPECT_EQ(0, card->uidReads);
}

TEST_F(DESFireStorageTest, WritesWithTheUIDKeyFirst)
{
    encodeCard();
    ai->masterCardKey = aesKey(0x10, true);
    card->keys[0][0]  = cardSecret(0, 0, ai->masterCardKey);
    service.writeData(location, ai, nullptr, {5, 6, 7, 8}, CB_DEFAULT);
    EXPECT_EQ((ByteVector{5, 6, 7, 8}), card->content);
    EXPECT_FALSE(refused());
    ASSERT_FALSE(card->authentications.empty());
    EXPECT_EQ((std::pair<unsigned int, int>{AID, UID_KEYNO}), card->authentications.front());
}

TEST_F(DESFireStorageTest, EncodesACardThatCanBeReadBack)
{
    // Blank application keys, and the UID key is already configured.
    auto current            = std::make_shared<DESFireAccessInfo>();
    current->masterCardKey  = ai->masterCardKey;
    current->readKey        = std::make_shared<DESFireKey>();
    current->writeKey       = std::make_shared<DESFireKey>();
    current->uidKey         = aesKey(0x23);
    current->uidKeyno       = UID_KEYNO;

    service.writeData(location, current, ai, {5, 6, 7, 8}, CB_DEFAULT);
    EXPECT_EQ(UID_KEYNO + 1, card->maxNbKeys);
    const auto expected = card->keys[AID];
    encodeCard();
    EXPECT_EQ(card->keys[AID], expected);
    EXPECT_FALSE(refused());

    // The card is presented again, with another random UID.
    card->content = {5, 6, 7, 8};
    chip->getCrypto()->clearKeys();
    chip->getCrypto()->setIdentifier({0x08, 1, 1, 1});
    chip->setHasRealUID(false);
    EXPECT_EQ((ByteVector{5, 6, 7, 8}), service.readData(location, ai, 4, CB_DEFAULT));
}

TEST_F(DESFireStorageTest, ChangesTheUIDKey)
{
    encodeCard();
    auto next      = std::make_shared<DESFireAccessInfo>(*ai);
    next->uidKey   = aesKey(0x77);
    service.writeData(location, ai, next, {5, 6, 7, 8}, CB_DEFAULT);
    EXPECT_EQ(ByteVector(16, 0x77), card->keys[AID][UID_KEYNO]);
    EXPECT_EQ(cardSecret(AID, READ_KEYNO, ai->readKey), card->keys[AID][READ_KEYNO]);
}

TEST_F(DESFireStorageTest, ErasesTheApplicationWithTheMasterApplicationKey)
{
    encodeCard();
    card->files       = {1, 2};
    ai->masterCardKey = std::make_shared<DESFireKey>();
    service.erase(location, ai);
    EXPECT_EQ((Authentications{{AID, UID_KEYNO}, {AID, 0}}), card->authentications);
    EXPECT_TRUE(card->files.empty());
    EXPECT_EQ(ByteVector(16, 0), card->keys[AID][0]);
    EXPECT_EQ(cardSecret(AID, READ_KEYNO, ai->readKey), card->keys[AID][READ_KEYNO]);
}

TEST_F(DESFireStorageTest, EraseWithAWrongMasterApplicationKeyChangesNothing)
{
    encodeCard();
    const auto keys          = card->keys;
    ai->masterCardKey        = std::make_shared<DESFireKey>();
    ai->masterApplicationKey = aesKey(0x99);
    EXPECT_THROW(service.erase(location, ai), CardException);
    EXPECT_EQ((std::set<unsigned char>{1}), card->files);
    EXPECT_EQ(keys, card->keys);
}

TEST_F(DESFireStorageTest, RejectsConflictingUIDKeysBeforeUsingTheCard)
{
    encodeCard();
    for (const unsigned char keyno : {static_cast<unsigned char>(0), READ_KEYNO, WRITE_KEYNO,
                                      static_cast<unsigned char>(0x0E)})
    {
        SCOPED_TRACE(static_cast<int>(keyno));
        auto next      = std::make_shared<DESFireAccessInfo>(*ai);
        next->uidKeyno = keyno;
        EXPECT_THROW(service.writeData(location, ai, next, {5}, CB_DEFAULT), std::invalid_argument);
    }
    EXPECT_TRUE(card->authentications.empty());
}

TEST_F(DESFireStorageTest, AccessControlServiceUsesTheUIDKey)
{
    encodeCard();
    auto format = std::make_shared<Wiegand26Format>();
    format->setUid(1234);
    format->setFacilityCode(56);
    card->content = format->getLinearData();
    AccessControlCardService accessControl(chip);
    const auto read = std::dynamic_pointer_cast<Wiegand26Format>(
        accessControl.readFormat(std::make_shared<Wiegand26Format>(), location, ai));
    ASSERT_TRUE(read);
    EXPECT_EQ(1234, read->getUid());
    EXPECT_EQ(56, read->getFacilityCode());
    EXPECT_EQ((Authentications{{AID, UID_KEYNO}, {AID, READ_KEYNO}}), card->authentications);
}

TEST(DESFireAccessInfoTest, UIDKeyIsOptionalInXml)
{
    DESFireAccessInfo ai;
    boost::property_tree::ptree tree;
    ai.serialize(tree);
    auto &old = tree.get_child(ai.getDefaultXmlNodeName());
    EXPECT_FALSE(old.get_child_optional("UIDKey"));
    EXPECT_FALSE(old.get_child_optional("UIDKeyno"));

    ai.uidKey   = aesKey(0x23);
    ai.uidKeyno = 3;
    boost::property_tree::ptree newTree;
    ai.serialize(newTree);
    DESFireAccessInfo loaded;
    loaded.unSerialize(newTree.get_child(ai.getDefaultXmlNodeName()));
    EXPECT_EQ(*ai.uidKey, *loaded.uidKey);
    EXPECT_EQ(3, loaded.uidKeyno);

    // An older configuration does not keep the previous key.
    loaded.unSerialize(old);
    EXPECT_TRUE(loaded.uidKey->isEmpty());
    EXPECT_EQ(0, loaded.uidKeyno);
}

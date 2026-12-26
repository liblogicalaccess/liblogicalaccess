#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <memory>

#include <boost/property_tree/ptree.hpp>
#include <openssl/evp.h>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1accessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1chip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/nfctag2cardservice.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcpcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/acsacrreaderunit.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>
#include <logicalaccess/services/uidchanger/uidchangerservice.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{
const ByteVector NAK = {0x63, 0x00};

ByteVector tripleDes(const ByteVector &key, const ByteVector &iv, const ByteVector &in,
                     bool encrypt)
{
    ByteVector out(in.size() + 8);
    int length          = 0;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    EVP_CipherInit_ex(ctx, EVP_des_ede_cbc(), nullptr, key.data(), iv.data(), encrypt);
    EVP_CIPHER_CTX_set_padding(ctx, 0);
    EVP_CipherUpdate(ctx, out.data(), &length, in.data(), static_cast<int>(in.size()));
    EVP_CIPHER_CTX_free(ctx);
    out.resize(length);
    return out;
}

/// A card on an ACS reader: FF 00 00 00 passes a command to the card unchanged.
struct FakeCard
{
    explicit FakeCard(int pages)
        : memory(pages * 4, 0x00)
        , readable(pages)
    {
    }

    ByteVector operator()(const ByteVector &apdu)
    {
        ByteVector answer = NAK;
        if (apdu[1] == 0xCA)
            answer = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x90, 0x00};
        else if (apdu[1] == 0xB0 && apdu[3] < readable)
        {
            answer.clear();
            for (size_t i = 0; i < 16; ++i) // starts again at page 0 after the last page
                answer.push_back(memory[(apdu[3] * 4 + i) % (readable * 4)]);
            answer.insert(answer.end(), {0x90, 0x00});
        }
        else if (apdu[1] == 0xD6 && apdu[3] * 4u < memory.size())
        {
            writes.push_back(apdu[3]);
            std::copy_n(apdu.begin() + 5, 4, memory.begin() + apdu[3] * 4);
            answer = {0x90, 0x00};
        }
        else if (apdu[1] == 0x00)
        {
            const ByteVector command(apdu.begin() + 5, apdu.end());
            raw.push_back(command);
            answer = card(command);
            if (answer.empty())
                return NAK;
            answer.insert(answer.end(), {0x90, 0x00});
        }
        return answer;
    }

    /// Ultralight C authentication, MF0ICU2 datasheet, section 7.5.5.
    ByteVector card(const ByteVector &command)
    {
        if (!key.empty() && command == ByteVector{0x1A, 0x00})
        {
            encRndB           = tripleDes(key, ByteVector(8, 0x00), rndB, true);
            ByteVector answer = {0xAF};
            answer.insert(answer.end(), encRndB.begin(), encRndB.end());
            return answer;
        }
        if (!key.empty() && command.size() == 17 && command[0] == 0xAF)
        {
            const ByteVector received(command.begin() + 1, command.end());
            const ByteVector plain = tripleDes(key, encRndB, received, false);
            ByteVector expected    = rndB;
            std::rotate(expected.begin(), expected.begin() + 1, expected.end());
            if (!std::equal(expected.begin(), expected.end(), plain.begin() + 8))
                return {};
            ByteVector rndA(plain.begin(), plain.begin() + 8);
            std::rotate(rndA.begin(), rndA.begin() + 1, rndA.end());
            const ByteVector enc =
                tripleDes(key, ByteVector(received.end() - 8, received.end()), rndA, true);
            ByteVector answer = {0x00};
            answer.insert(answer.end(), enc.begin(), enc.end());
            authenticated = true;
            return answer;
        }
        const auto found = answers.find(command);
        return found == answers.end() ? ByteVector() : found->second;
    }

    ByteVector memory;
    int readable;
    std::vector<int> writes;
    std::vector<ByteVector> raw;
    std::map<ByteVector, ByteVector> answers;
    ByteVector key;
    const ByteVector rndB = {0x51, 0xE7, 0x64, 0x60, 0x26, 0x78, 0xDF, 0x2B};
    ByteVector encRndB;
    bool authenticated = false;
};

class Reader : public ACSACRReaderUnit
{
  public:
    Reader()
        : ACSACRReaderUnit("Test reader")
    {
    }

    /// What happens when a card is connected.
    std::shared_ptr<MifareUltralightChip> connectCard(std::shared_ptr<FakeCard> card)
    {
        setDataTransport(std::make_shared<FakeDataTransport>(
            [card](const ByteVector &apdu) { return (*card)(apdu); }));
        return std::dynamic_pointer_cast<MifareUltralightChip>(
            adjustChip(createChip("MifareUltralight")));
    }
};

struct Bench
{
    explicit Bench(int pages, const ByteVector &key = ByteVector())
        : card(std::make_shared<FakeCard>(pages))
        , reader(std::make_shared<Reader>())
    {
        card->key = key;
        if (!key.empty())
            card->readable = 44; // An Ultralight C refuses to read from page 2Ch.
    }

    void connect() { chip = reader->connectCard(card); }

    std::shared_ptr<FakeCard> card;
    std::shared_ptr<Reader> reader;
    std::shared_ptr<MifareUltralightChip> chip;
};

const ByteVector DEFAULT_KEY = {0x49, 0x45, 0x4D, 0x4B, 0x41, 0x45, 0x52, 0x42,
                                0x21, 0x4E, 0x41, 0x43, 0x55, 0x4F, 0x59, 0x46};
}

TEST(MifareUltralight, PlainCardStaysPlain)
{
    Bench b(16);
    b.connect();
    ASSERT_TRUE(b.chip);
    EXPECT_EQ("MifareUltralight", b.chip->getCardType());
    EXPECT_EQ("Mifare Ultralight", b.chip->getRootLocationNode()->getName());
    EXPECT_EQ(16u, b.chip->getRootLocationNode()->getChildrens().size());
    EXPECT_TRUE(b.card->writes.empty());
}

TEST(MifareUltralightC, IsDetectedAndAuthenticatedWithTheDefaultKey)
{
    Bench b(48, DEFAULT_KEY);
    b.connect();
    ASSERT_TRUE(b.chip);
    EXPECT_EQ("MifareUltralightC", b.chip->getCardType());
    EXPECT_TRUE(b.card->authenticated);
}

TEST(MifareUltralightC, IsDetectedWithAnotherKey)
{
    ByteVector key(16, 0x11);
    std::fill(key.begin() + 8, key.end(), 0x22);
    Bench b(48, key);
    b.connect();
    ASSERT_TRUE(b.chip);
    EXPECT_EQ("MifareUltralightC", b.chip->getCardType());
    EXPECT_FALSE(b.card->authenticated);

    auto commands =
        std::dynamic_pointer_cast<MifareUltralightCCommands>(b.chip->getCommands());
    ASSERT_TRUE(commands);
    commands->authenticate(std::make_shared<TripleDESKey>(key));
    EXPECT_TRUE(b.card->authenticated);
}

TEST(MifareUltralightC, HasItsOwnNameAndSize)
{
    Bench b(48, DEFAULT_KEY);
    b.chip = std::dynamic_pointer_cast<MifareUltralightChip>(
        [&] {
            b.connect(); // sets the transport
            return b.reader->createChip("MifareUltralightC");
        }());
    ASSERT_TRUE(b.chip);
    const auto root = b.chip->getRootLocationNode();
    EXPECT_EQ("Mifare Ultralight C", root->getName());
    EXPECT_EQ(48u, root->getChildrens().size());
}

TEST(MifareUltralightC, NdefAreaEndsBeforeTheLockBytes)
{
    Bench b(48, DEFAULT_KEY);
    b.connect();
    auto chip = std::dynamic_pointer_cast<MifareUltralightChip>(
        b.reader->createChip("MifareUltralightC"));
    std::dynamic_pointer_cast<NFCTag2CardService>(chip->getService(CST_NFC_TAG))
        ->writeCapabilityContainer();
    // User memory: pages 4 to 39, 144 bytes.
    EXPECT_EQ((ByteVector{0xE1, 0x10, 0x12, 0x00}),
              ByteVector(b.card->memory.begin() + 12, b.card->memory.begin() + 16));
}

TEST(MifareUltralight, ChangeUidWritesBothCheckBytes)
{
    Bench b(16);
    b.connect();
    // Internal byte, lock bytes: they must stay.
    b.card->memory[9]  = 0x48;
    b.card->memory[10] = 0x10;
    b.card->memory[11] = 0x20;

    std::dynamic_pointer_cast<UIDChangerCardService>(b.chip->getService(CST_UID_CHANGER))
        ->changeUID({0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66});

    const unsigned char bcc0 = 0x88 ^ 0x04 ^ 0x11 ^ 0x22;
    const unsigned char bcc1 = 0x33 ^ 0x44 ^ 0x55 ^ 0x66;
    EXPECT_EQ((ByteVector{0x04, 0x11, 0x22, bcc0, 0x33, 0x44, 0x55, 0x66, bcc1, 0x48,
                          0x10, 0x20}),
              ByteVector(b.card->memory.begin(), b.card->memory.begin() + 12));
}

namespace
{
const ByteVector GET_VERSION = {0x60};
const ByteVector UL11        = {0x00, 0x04, 0x03, 0x01, 0x01, 0x00, 0x0B, 0x03};
const ByteVector UL21        = {0x00, 0x04, 0x03, 0x01, 0x01, 0x00, 0x0E, 0x03};
const ByteVector NTAG212     = {0x00, 0x04, 0x04, 0x01, 0x01, 0x00, 0x0E, 0x03};
const ByteVector NTAG215     = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, 0x11, 0x03};

struct Model
{
    ByteVector version;
    std::string type;
    std::string name;
    size_t pages;
    size_t lastUserPage;
    unsigned char ndefSize;
};

/// A connected card that answers to GET_VERSION.
struct EV1Bench : Bench
{
    EV1Bench(const ByteVector &version, int pages)
        : Bench(pages)
    {
        card->answers[GET_VERSION] = version;
        connect();
        ev1 = std::dynamic_pointer_cast<MifareUltralightEV1Chip>(chip);
    }

    std::shared_ptr<MifareUltralightEV1Chip> ev1;
};

std::shared_ptr<MifareUltralightEV1AccessInfo> accessInfo(const std::string &password,
                                                          const std::string &pack)
{
    auto ai = std::make_shared<MifareUltralightEV1AccessInfo>();
    ai->password->fromString(password);
    ai->pack->fromString(pack);
    return ai;
}

std::shared_ptr<Location> page(int number)
{
    auto location  = std::make_shared<MifareUltralightLocation>();
    location->page = number;
    return location;
}
}

TEST(MifareUltralightEV1, ModelsAreRecognized)
{
    for (const Model &model :
         {Model{UL11, "MifareUltralightEV1", "Mifare Ultralight EV1", 20, 15, 0x06},
          Model{UL21, "MifareUltralightEV1", "Mifare Ultralight EV1", 41, 35, 0x10},
          Model{NTAG212, "NTAG21x", "NTAG212", 41, 35, 0x10},
          Model{NTAG215, "NTAG21x", "NTAG215", 135, 129, 0x3E}})
    {
        EV1Bench b(model.version, static_cast<int>(model.pages));
        ASSERT_TRUE(b.ev1);
        EXPECT_EQ(model.type, b.ev1->getCardType());
        EXPECT_EQ("MifareUltralight", b.ev1->getGenericCardType());

        const auto root = b.chip->getRootLocationNode();
        EXPECT_EQ(model.name, root->getName());
        const auto blocks = root->getChildrens();
        ASSERT_EQ(model.pages, blocks.size());
        // Lock bytes, configuration and password aren't offered for writing.
        for (size_t i = 3; i < blocks.size(); ++i)
            EXPECT_EQ(i <= model.lastUserPage, blocks[i]->getCanWrite()) << i;

        std::dynamic_pointer_cast<NFCTag2CardService>(b.chip->getService(CST_NFC_TAG))
            ->writeCapabilityContainer();
        EXPECT_EQ(model.ndefSize, b.card->memory[14]) << model.name;
    }
}

TEST(MifareUltralightEV1, OtherProductsAreNotTakenForAnEV1)
{
    // NTAG I2C
    EV1Bench b({0x00, 0x04, 0x04, 0x05, 0x02, 0x01, 0x13, 0x03}, 60);
    EXPECT_EQ("MifareUltralight", b.chip->getCardType());
}

TEST(MifareUltralightEV1, ForcedTypeAsksTheCardForItsModel)
{
    EV1Bench b(NTAG215, 135);
    const auto chip = std::dynamic_pointer_cast<MifareUltralightChip>(
        b.reader->createChip("NTAG21x"));
    ASSERT_TRUE(chip);
    EXPECT_EQ("NTAG215", chip->getRootLocationNode()->getName());
}

TEST(MifareUltralightEV1, Commands)
{
    // MF0ULx1 datasheet, sections 10.3 and 10.6 to 10.10.
    EV1Bench b(UL11, 20);
    ByteVector pages(12), signature(32);
    for (size_t i = 0; i < pages.size(); ++i)
        pages[i] = static_cast<unsigned char>(i);
    for (size_t i = 0; i < signature.size(); ++i)
        signature[i] = static_cast<unsigned char>(0x80 + i);
    auto &answers                                 = b.card->answers;
    answers[{0x3A, 0x04, 0x06}]                   = pages;
    answers[{0x39, 0x02}]                         = {0x56, 0x34, 0x12};
    answers[{0xA5, 0x02, 0x56, 0x34, 0x12, 0x00}] = {0x0A};
    answers[{0xA5, 0x01, 0x01, 0x00, 0x00, 0x00}] = {0x04};
    answers[{0x3E, 0x00}]                         = {0xBD};
    answers[{0x3E, 0x01}]                         = {0x00};
    answers[{0x1B, 0x01, 0x02, 0x03, 0x04}]       = {0xAB, 0xCD};
    answers[{0x3C, 0x00}]                         = signature;
    const auto commands = b.ev1->getMifareUltralightEV1Commands();
    ASSERT_TRUE(commands);

    EXPECT_EQ(0x0B, commands->getVersion().storageSize);
    EXPECT_EQ(pages, commands->fastRead(4, 6));
    EXPECT_EQ(0x123456u, commands->readCounter(2));
    EXPECT_NO_THROW(commands->incrementCounter(2, 0x123456));
    EXPECT_THROW(commands->incrementCounter(1, 1), CardException);
    EXPECT_TRUE(commands->checkCounter(0));
    EXPECT_FALSE(commands->checkCounter(1));
    EXPECT_EQ((ByteVector{0xAB, 0xCD}), commands->authenticatePassword({1, 2, 3, 4}));
    EXPECT_ANY_THROW(commands->authenticatePassword({4, 3, 2, 1}));
    EXPECT_EQ(signature, commands->readSignature());

    const size_t sent = b.card->raw.size();
    EXPECT_THROW(commands->readCounter(3), std::invalid_argument);
    EXPECT_THROW(commands->incrementCounter(0, 0x1000000), std::invalid_argument);
    EXPECT_THROW(commands->authenticatePassword({1, 2, 3}), std::invalid_argument);
    EXPECT_THROW(commands->fastRead(6, 4), std::invalid_argument);
    EXPECT_EQ(sent, b.card->raw.size());
}

TEST(MifareUltralightEV1, StorageSendsThePassword)
{
    EV1Bench b(UL11, 20);
    const ByteVector authenticate = {0x1B, 0x01, 0x02, 0x03, 0x04};
    b.card->answers[authenticate] = {0xAB, 0xCD};
    const auto storage            = std::dynamic_pointer_cast<StorageCardService>(
        b.chip->getService(CST_STORAGE));

    storage->readData(page(4), nullptr, 4, CB_DEFAULT);
    storage->readData(page(4), b.chip->createAccessInfo(), 4, CB_DEFAULT);
    EXPECT_NE(authenticate, b.card->raw.back());

    storage->readData(page(4), accessInfo("01 02 03 04", "ab cd"), 4, CB_DEFAULT);
    EXPECT_EQ(authenticate, b.card->raw.back());
    storage->readData(page(4), accessInfo("01 02 03 04", ""), 4, CB_DEFAULT);

    // Wrong PACK, then wrong password: nothing is written.
    EXPECT_THROW(storage->writeData(page(4), accessInfo("01 02 03 04", "ab ce"), nullptr,
                                    ByteVector(4, 0x55), CB_DEFAULT),
                 CardException);
    EXPECT_ANY_THROW(storage->writeData(page(4), accessInfo("01 02 03 05", ""), nullptr,
                                        ByteVector(4, 0x55), CB_DEFAULT));
    EXPECT_TRUE(b.card->writes.empty());
}

TEST(MifareUltralightEV1, StorageChangesThePassword)
{
    EV1Bench b(UL21, 41);
    std::dynamic_pointer_cast<StorageCardService>(b.chip->getService(CST_STORAGE))
        ->writeData(page(4), nullptr, accessInfo("01 02 03 04", "ab cd"),
                    ByteVector(4, 0x55), CB_DEFAULT);
    // Figure 6 of the datasheet: PWD in page 39, PACK in page 40.
    EXPECT_EQ((std::vector<int>{4, 39, 40}), b.card->writes);
    EXPECT_EQ((ByteVector{0x01, 0x02, 0x03, 0x04, 0xAB, 0xCD, 0x00, 0x00}),
              ByteVector(b.card->memory.begin() + 39 * 4, b.card->memory.end()));
}

TEST(MifareUltralightEV1, OtherReadersOnlyHaveThePlainCommands)
{
    auto reader = std::make_shared<PCSCReaderUnit>("Test reader");
    auto chip   = std::dynamic_pointer_cast<MifareUltralightEV1Chip>(
        reader->createChip("MifareUltralightEV1"));
    ASSERT_TRUE(chip);
    EXPECT_TRUE(chip->getMifareUltralightCommands());
    EXPECT_FALSE(chip->getMifareUltralightEV1Commands());
    // A password that can't be sent is an error, it isn't skipped.
    EXPECT_THROW(
        std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE))
            ->readData(page(4), accessInfo("01 02 03 04", ""), 4, CB_DEFAULT),
        LibLogicalAccessException);
}

template <typename T>
class MifareUltralightAccessInfos : public testing::Test
{
};
using AccessInfoTypes =
    testing::Types<MifareUltralightAccessInfo, MifareUltralightCAccessInfo,
                   MifareUltralightEV1AccessInfo, MifareUltralightAESAccessInfo>;
TYPED_TEST_SUITE(MifareUltralightAccessInfos, AccessInfoTypes);

TYPED_TEST(MifareUltralightAccessInfos, XmlRoundTrip)
{
    TypeParam original, copy;
    original.generateInfos();
    original.lockPage = true;
    EXPECT_FALSE(copy == original);

    boost::property_tree::ptree tree;
    original.serialize(tree);
    copy.unSerialize(tree.get_child(original.getDefaultXmlNodeName()));
    EXPECT_TRUE(copy == original);
}

namespace
{
/// Locks a page through the storage service and returns the bytes written to the card.
ByteVector lockedBy(Bench &b, int number,
                    std::shared_ptr<MifareUltralightAccessInfo> toWrite =
                        std::make_shared<MifareUltralightAccessInfo>())
{
    toWrite->lockPage = true;
    b.card->writes.clear();
    std::dynamic_pointer_cast<StorageCardService>(b.chip->getService(CST_STORAGE))
        ->writeData(page(number), nullptr, toWrite, ByteVector(4, 0x00), CB_DEFAULT);
    if (b.card->writes.size() != 2)
        return {};
    const int lockPage = b.card->writes.back();
    ByteVector result  = {static_cast<unsigned char>(lockPage)};
    result.insert(result.end(), b.card->memory.begin() + lockPage * 4,
                  b.card->memory.begin() + lockPage * 4 + 4);
    return result;
}
}

TEST(MifareUltralightLock, StaticLockBytes)
{
    Bench b(16);
    b.connect();
    EXPECT_EQ((ByteVector{2, 0x00, 0x00, 0x10, 0x00}), lockedBy(b, 4));
    EXPECT_EQ((ByteVector{2, 0x00, 0x00, 0x00, 0x80}), lockedBy(b, 15));
}

TEST(MifareUltralightLock, DynamicLockBytes)
{
    // MF0ULx1 figure 9, NTAG210/212 figure 8, NTAG213/215/216 figures 10 to 12.
    const ByteVector NTAG213 = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, 0x0F, 0x03};
    const ByteVector NTAG216 = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, 0x13, 0x03};
    struct Case
    {
        ByteVector version;
        int pages, page;
        ByteVector expected;
    };
    for (const Case &c : {Case{UL21, 41, 4, {2, 0x00, 0x00, 0x10, 0x00}},
                          Case{UL21, 41, 16, {36, 0x01, 0x00, 0x00, 0x00}},
                          Case{UL21, 41, 31, {36, 0x80, 0x00, 0x00, 0x00}},
                          Case{UL21, 41, 35, {36, 0x00, 0x02, 0x00, 0x00}},
                          Case{NTAG212, 41, 35, {36, 0x00, 0x02, 0x00, 0x00}},
                          Case{NTAG213, 45, 39, {40, 0x00, 0x08, 0x00, 0x00}},
                          Case{NTAG215, 135, 31, {130, 0x01, 0x00, 0x00, 0x00}},
                          Case{NTAG215, 135, 129, {130, 0x80, 0x00, 0x00, 0x00}},
                          Case{NTAG216, 231, 225, {226, 0x00, 0x20, 0x00, 0x00}}})
    {
        EV1Bench b(c.version, c.pages);
        EXPECT_EQ(c.expected, lockedBy(b, c.page)) << c.pages << " pages, " << c.page;
    }
}

TEST(MifareUltralightLock, UltralightC)
{
    // MF0ICU2 datasheet, lock bytes 2 and 3.
    Bench b(48, DEFAULT_KEY);
    b.connect();
    auto ai = std::make_shared<MifareUltralightCAccessInfo>();
    ai->key = nullptr; // Keep the key of the card.
    EXPECT_EQ((ByteVector{2, 0x00, 0x00, 0x10, 0x00}), lockedBy(b, 4, ai));
    EXPECT_EQ((ByteVector{40, 0x02, 0x00, 0x00, 0x00}), lockedBy(b, 16, ai));
    EXPECT_EQ((ByteVector{40, 0x80, 0x00, 0x00, 0x00}), lockedBy(b, 39, ai));
}

TEST(MifareUltralightLock, PagesWithoutLockBitAreRefused)
{
    Bench plain(16);
    plain.connect();
    EV1Bench ul11(UL11, 20), ul21(UL21, 41);
    for (const auto &commands : {plain.chip->getMifareUltralightCommands(),
                                 ul11.chip->getMifareUltralightCommands()})
    {
        EXPECT_THROW(commands->lockPage(2), std::invalid_argument);
        EXPECT_THROW(commands->lockPage(16), std::invalid_argument);
    }
    EXPECT_THROW(ul21.chip->getMifareUltralightCommands()->lockPage(36),
                 std::invalid_argument);
    EXPECT_TRUE(plain.card->writes.empty());
    EXPECT_TRUE(ul11.card->writes.empty());
    EXPECT_TRUE(ul21.card->writes.empty());

    // The data isn't written either.
    auto toWrite      = std::make_shared<MifareUltralightAccessInfo>();
    toWrite->lockPage = true;
    EXPECT_THROW(std::dynamic_pointer_cast<StorageCardService>(
                     ul21.chip->getService(CST_STORAGE))
                     ->writeData(page(36), nullptr, toWrite, ByteVector(4), CB_DEFAULT),
                 std::invalid_argument);
    EXPECT_TRUE(ul21.card->writes.empty());
}

TEST(MifareUltralightC, EmptyKeyDoesNotChangeTheKeyOfTheCard)
{
    Bench b(48, DEFAULT_KEY);
    b.connect();
    const auto storage = std::dynamic_pointer_cast<StorageCardService>(
        b.chip->getService(CST_STORAGE));
    auto ai = std::make_shared<MifareUltralightCAccessInfo>();
    ASSERT_TRUE(ai->key->isEmpty());

    storage->writeData(page(4), nullptr, ai, ByteVector(4, 0x55), CB_DEFAULT);
    EXPECT_EQ(std::vector<int>{4}, b.card->writes);

    // A key of zeros can still be written, if it is explicit.
    b.card->writes.clear();
    ai->key->fromString("00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
    storage->writeData(page(4), nullptr, ai, ByteVector(4, 0x55), CB_DEFAULT);
    EXPECT_EQ((std::vector<int>{4, 44, 45, 46, 47}), b.card->writes);
}

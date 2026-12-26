/**
 * Mifare Ultralight AES. The messages are those of NXP AN13452 and of the MF0AES(H)20 data
 * sheet: no real card was available.
 */

#include <gtest/gtest.h>

#include <deque>
#include <memory>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaeschip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightlocation.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightaespcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/acsacrreaderunit.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include "fake_datatransport.hpp"

using namespace logicalaccess;

namespace
{
ByteVector hex(const std::string &text)
{
    return BufferHelper::fromHexString(text);
}

/// The commands expected by the card, in order, and its answers.
class Script
{
  public:
    ~Script()
    {
        EXPECT_TRUE(d_exchanges.empty()) << d_exchanges.size() << " command(s) not received";
    }

    void expect(const std::string &command, const std::string &answer)
    {
        d_exchanges.push_back({command, answer});
    }

    std::string answer(const ByteVector &command)
    {
        const std::string received = BufferHelper::getHex(command);
        EXPECT_FALSE(d_exchanges.empty()) << "Unexpected command " << received;
        if (d_exchanges.empty())
            return "";
        const auto exchange = d_exchanges.front();
        d_exchanges.pop_front();
        EXPECT_EQ(exchange.first, received);
        return exchange.first == received ? exchange.second : "";
    }

  private:
    std::deque<std::pair<std::string, std::string>> d_exchanges;
};

/// The commands, right on the card, with a known random number.
class Card : public MifareUltralightAESCommands
{
  public:
    ByteVector sendRawCommand(const ByteVector &data) override
    {
        return hex(script.answer(data));
    }

    ByteVector generateRandom() override { return hex(random); }

    using MifareUltralightAESCommands::readProtectedPages;
    using MifareUltralightAESCommands::writeProtectedPage;

    /// AN13452, table 4.
    void authenticateAsInTheExample(bool secureMessaging)
    {
        random = "42BDF7E08E110F14B6D3323D14F1C2B9";
        script.expect("1A00", "AF374142DAFB0AB97183D846EB7ED379E0");
        script.expect("AF794693B2A31E7F10964A2BD834590AC485F84E9F8B13197AB32433346F60B821",
                      "00A17673DCC20D27EE80584ACCFC39E0A3");
        authenticate(nullptr, MifareUltralightAESKeyNumber::DataProtection, secureMessaging);
    }

    Script script;
    std::string random;
};

}

TEST(MifareUltralightAES, AuthenticationOfTheDataSheet)
{
    Card card;
    card.random = "F29B0123F5C00DF612487BBF42468C7E";
    card.script.expect("1A01", "AFD5A847B84862FF3874A7F07B8DDF351B");
    // The message of the data sheet lacks a byte (AF) that is in its encrypted data.
    card.script.expect("AFCDF22C5F7A92F0AF0155612B9B236AC7A424BC5238D41AD041B8165B7D99E524",
                       "002C743D6B1E128F8076BD197B76012CE8");
    card.authenticate(nullptr, MifareUltralightAESKeyNumber::UIDRetrieval);
    EXPECT_FALSE(card.hasSecureSession());
}

TEST(MifareUltralightAES, SecureMessaging)
{
    // AN13452, section 4.1
    Card card;
    card.authenticateAsInTheExample(true);
    EXPECT_TRUE(card.hasSecureSession());

    card.script.expect("601D5DE802D6751670", "0004030104000F03235C940315BE9A12");
    EXPECT_TRUE(MifareUltralightAESChip::hasVersion(card.getVersion()));
    card.script.expect("3004FD9FC13ECFD0FDF2",
                       "AABBCCDD00000000000000000000000076172B2C9F4B123C");
    EXPECT_EQ(hex("AABBCCDD000000000000000000000000"), card.readProtectedPages(4));
    card.script.expect("A204AABBCCDD876BA2ACF99B33A8", "EA81F87A65A80B91");
    card.writeProtectedPage(4, hex("AABBCCDD"));
    EXPECT_TRUE(card.hasSecureSession());
}

TEST(MifareUltralightAES, AWrongMACEndsTheSession)
{
    Card card;
    card.authenticateAsInTheExample(true);
    card.script.expect("601D5DE802D6751670", "0004030104000F03235C940315BE9A13");
    EXPECT_THROW(card.getVersion(), CardException);
    EXPECT_FALSE(card.hasSecureSession());

    card.authenticateAsInTheExample(true);
    card.script.expect("601D5DE802D6751670", "00"); // The card refuses the command.
    EXPECT_THROW(card.getVersion(), CardException);
    EXPECT_FALSE(card.hasSecureSession());
}

TEST(MifareUltralightAES, AWrongAnswerFailsTheAuthentication)
{
    Card card;
    card.random = "42BDF7E08E110F14B6D3323D14F1C2B9";
    card.script.expect("1A00", "AF374142DAFB0AB97183D846EB7ED379E0");
    card.script.expect("AF794693B2A31E7F10964A2BD834590AC485F84E9F8B13197AB32433346F60B821",
                       "00A17673DCC20D27EE80584ACCFC39E0A4");
    EXPECT_THROW(card.authenticate(nullptr), CardException);
    card.script.expect("1A00", "AF374142DAFB0AB9");
    EXPECT_THROW(card.authenticate(nullptr), CardException);
}

TEST(MifareUltralightAES, WritesTheKeysFromTheirLastByte)
{
    // Data sheet, section 8.6.3
    Card card;
    const auto key = std::make_shared<AES128Key>("000102030405060708090A0B0C0D0E0F");
    card.script.expect("A2300F0E0D0C", "0A");
    card.script.expect("A2310B0A0908", "0A");
    card.script.expect("A23207060504", "0A");
    card.script.expect("A23303020100", "0A");
    card.changeKey(key);
    card.script.expect("A2340F0E0D0C", "00"); // NAK: nothing else is written
    EXPECT_THROW(card.changeKey(key, MifareUltralightAESKeyNumber::UIDRetrieval),
                 CardException);
    card.changeKey(nullptr);
    card.changeKey(std::make_shared<AES128Key>());
    EXPECT_THROW(card.changeKey(key, MifareUltralightAESKeyNumber::Originality),
                 std::invalid_argument);
    card.script.expect("A22D60000000", "0A");
    card.lockKeys(true, false, true);
}

TEST(MifareUltralightAES, Settings)
{
    // AN13452, table 4: MAC, protection from page 12h, for reading too.
    Card card;
    MifareUltralightAESConfiguration configuration;
    EXPECT_EQ(hex("0000003C8C050000"), configuration.encode());
    configuration.secureMessaging      = true;
    configuration.protectedFrom        = 0x12;
    configuration.freeCounterIncrement = false;
    configuration.freeCounterRead      = false;
    card.script.expect("A22A80050000", "0A");
    card.script.expect("A22902000012", "0A");
    card.writeConfiguration(configuration);

    card.script.expect("3029", "0100001248052C010000000000000000");
    const auto read = card.readConfiguration();
    EXPECT_TRUE(read.randomID);
    EXPECT_FALSE(read.secureMessaging);
    EXPECT_FALSE(read.protectReading);
    EXPECT_TRUE(read.lockConfiguration);
    EXPECT_TRUE(read.freeCounterIncrement);
    EXPECT_FALSE(read.freeCounterRead);
    EXPECT_EQ(300, read.failedAuthenticationLimit);
    EXPECT_EQ(hex("0100001248052C01"), read.encode());

    configuration.failedAuthenticationLimit = 1023;
    EXPECT_THROW(configuration.encode(), std::invalid_argument);
}

TEST(MifareUltralightAES, OriginalitySignature)
{
    // AN13452, section 6.1.2
    const std::string signature = "1824472A4CC927C7CA423F2B75E8E15CD26F682D3D633B3E032879B11D2E"
                                  "7C0E5BDC720D7D4F3AB04DEC7229EC213C89";
    Card card;
    card.script.expect("3000", "042F68CB924570802700000000000000");
    card.script.expect("3C00", signature);
    EXPECT_TRUE(card.checkOriginality());
    EXPECT_FALSE(MifareUltralightAESCommands::verifySignature(hex("042F6892457081"),
                                                              hex(signature)));
    EXPECT_THROW(card.writeSignature(ByteVector(47)), std::invalid_argument);
    card.script.expect("AC02", "0A");
    card.lockSignature(MifareUltralightAESCommands::SignatureLock::PermanentlyLocked);
}

TEST(MifareUltralightAES, Counters)
{
    Card card;
    card.script.expect("3902", "563412");
    EXPECT_EQ(0x123456u, card.readCounter(2));
    card.script.expect("A50001000000", "0A");
    card.incrementCounter(0, 1);
    card.script.expect("A50001000000", "04");
    EXPECT_THROW(card.incrementCounter(0, 1), CardException);
}

TEST(MifareUltralightAES, LockBits)
{
    MifareUltralightAESChip chip;
    int block = 0;
    EXPECT_EQ(hex("00000010"), chip.getLockBits(12, block));
    EXPECT_EQ(2, block);
    EXPECT_EQ(hex("01000000"), chip.getLockBits(17, block));
    EXPECT_EQ(40, block);
    EXPECT_EQ(hex("80000000"), chip.getLockBits(30, block));
    EXPECT_EQ(hex("00010000"), chip.getLockBits(32, block));
    EXPECT_EQ(hex("00080000"), chip.getLockBits(39, block));
    EXPECT_THROW(chip.getLockBits(40, block), std::invalid_argument);
}

namespace
{
/// An ACS reader: FF 00 00 00 passes a command to the card.
class Reader : public ACSACRReaderUnit
{
  public:
    Reader()
        : ACSACRReaderUnit("Test reader")
    {
        setDataTransport(std::make_shared<FakeDataTransport>([this](const ByteVector &apdu) {
            ByteVector answer;
            if (apdu[1] == 0xCA)
                answer = hex("042F6892457080");
            else if (apdu[1] == 0xB0 || apdu[1] == 0xD6)
                answer = hex(reader.answer(apdu));
            else
                answer = hex(card.answer(ByteVector(apdu.begin() + 5, apdu.end())));
            const bool written = apdu[1] == 0xD6;
            const ByteVector status = answer.empty() && !written ? hex("6300") : hex("9000");
            answer.insert(answer.end(), status.begin(), status.end());
            return answer;
        }));
    }

    using ACSACRReaderUnit::adjustChip;

    Script reader;
    Script card;
};

class ReaderCommands : public MifareUltralightAESPCSCCommands<MifareUltralightCACSACRCommands>
{
    ByteVector generateRandom() override { return hex("42BDF7E08E110F14B6D3323D14F1C2B9"); }
};

/// A MAC with the session key of the example of AN13452.
std::string mac(const std::string &data)
{
    const ByteVector full = openssl::CMACCrypto::cmac(
        hex("D6B4F8AC7A66CFA041DC179A154543BF"), "aes", hex(data));
    ByteVector truncated;
    for (size_t i = 1; i < full.size(); i += 2)
        truncated.push_back(full[i]);
    return BufferHelper::getHex(truncated);
}

void expectAuthentication(Script &card)
{
    card.expect("1A00", "AF374142DAFB0AB97183D846EB7ED379E0");
    card.expect("AF794693B2A31E7F10964A2BD834590AC485F84E9F8B13197AB32433346F60B821",
                "00A17673DCC20D27EE80584ACCFC39E0A3");
}
}

TEST(MifareUltralightAESReader, IsDetectedWithoutAFailedAuthentication)
{
    auto reader = std::make_shared<Reader>();
    // The first command is the one for Ultralight C. The card is left before the second one,
    // that it would count as a failure.
    reader->card.expect("1A00", "AF374142DAFB0AB97183D846EB7ED379E0");
    reader->card.expect("60", "0004030204000F03");
    const auto chip = std::dynamic_pointer_cast<MifareUltralightAESChip>(
        reader->adjustChip(reader->createChip("MifareUltralight")));
    ASSERT_TRUE(chip);
    EXPECT_EQ("MifareUltralightAES", chip->getCardType());
    EXPECT_EQ("MifareUltralight", chip->getGenericCardType());
    EXPECT_TRUE(chip->getMifareUltralightAESCommands());
    EXPECT_EQ(60, chip->getNbBlocks(true));
    EXPECT_EQ(36, chip->getNbDataBlocks());
}

TEST(MifareUltralightAESReader, StorageUsesTheKey)
{
    auto reader          = std::make_shared<Reader>();
    const auto chip      = reader->createChip("MifareUltralightAES");
    const auto commands  = std::make_shared<ReaderCommands>();
    commands->setReaderCardAdapter(chip->getCommands()->getReaderCardAdapter());
    commands->setChip(chip);
    chip->setCommands(commands);
    const auto storage =
        std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    const auto location = std::make_shared<MifareUltralightLocation>();
    location->page      = 4;

    // No key: the reader reads alone.
    reader->reader.expect("FFB0000410", "AABBCCDD000000000000000000000000");
    EXPECT_EQ(hex("AABBCCDD"),
              storage->readData(location, chip->createAccessInfo(), 4, CB_DEFAULT));

    const auto ai =
        std::dynamic_pointer_cast<MifareUltralightAESAccessInfo>(chip->createAccessInfo());
    ai->key->setData(ByteVector(16, 0x00));
    ASSERT_FALSE(ai->key->isEmpty());
    expectAuthentication(reader->card);
    reader->reader.expect("FFB0000410", "AABBCCDD000000000000000000000000");
    storage->readData(location, ai, 4, CB_DEFAULT);

    // With MAC, everything goes to the card.
    ai->secureMessaging = true;
    expectAuthentication(reader->card);
    const std::string page = "AABBCCDD000000000000000000000000";
    reader->card.expect("3004" + mac("00003004"), page + mac("0100" + page));
    EXPECT_EQ(hex("AABBCCDD"), storage->readData(location, ai, 4, CB_DEFAULT));

    expectAuthentication(reader->card);
    reader->card.expect("A20401020304" + mac("0000A20401020304"), mac("0100"));
    storage->writeData(location, ai, nullptr, hex("01020304"), CB_DEFAULT);
}

TEST(MifareUltralightAESReader, OtherReadersOnlyHaveThePlainCommands)
{
    auto reader     = std::make_shared<PCSCReaderUnit>("Test reader");
    const auto chip = std::dynamic_pointer_cast<MifareUltralightAESChip>(
        reader->createChip("MifareUltralightAES"));
    ASSERT_TRUE(chip);
    EXPECT_TRUE(chip->getMifareUltralightCommands());
    EXPECT_FALSE(chip->getMifareUltralightAESCommands());
    // A key that can't be used is an error, it isn't skipped.
    const auto ai = std::make_shared<MifareUltralightAESAccessInfo>();
    ai->key->setData(ByteVector(16, 0x01));
    EXPECT_THROW(
        std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE))
            ->readData(std::make_shared<MifareUltralightLocation>(), ai, 4, CB_DEFAULT),
        LibLogicalAccessException);
}

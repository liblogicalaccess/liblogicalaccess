/**
 * Secure Dynamic Messaging (SDM / SUN): what is sent to the card to configure it, and the
 * verification of what the card inserts in the URL.
 */

#include <gtest/gtest.h>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3nfctag4cardservice.hpp>
#include <logicalaccess/plugins/cards/desfire/securedynamicmessaging.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>

#include <memory>
#include <string>
#include <vector>

using namespace logicalaccess;

namespace
{
/// Accepts everything, and remembers it.
class RecordingCard : public ISO7816ReaderCardAdapter
{
  public:
    ByteVector sendCommand(const ByteVector &apdu, long) override
    {
        apdus.push_back(BufferHelper::getHex(apdu));
        return apdu[0] == 0x90 ? ByteVector{0x91, 0x00} : ByteVector{0x90, 0x00};
    }

    std::vector<std::string> apdus;
};

/// The authentication and the encryption are tested elsewhere: what matters here is the settings.
class PlainEV3Commands : public DESFireEV3ISO7816Commands
{
  public:
    using DESFireEV3ISO7816Commands::changeFileSettings;

    void authenticate(unsigned char, std::shared_ptr<DESFireKey>) override
    {
    }

    void changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                            std::vector<DESFireAccessRights> accessRights, bool sdm,
                            unsigned int tmcLimit, bool uid, bool readCtr, bool readCtrLimit,
                            bool encFileData, bool ascii, DESFireAccessRights sdmAccessRights,
                            unsigned int uidOffset, unsigned int readCtrOffset,
                            unsigned int piccDataOffset, unsigned int macInputOffset,
                            unsigned int encOffset, unsigned int encLength,
                            unsigned int macOffset, unsigned int readCtrLimitValue) override
    {
        DESFireEV3ISO7816Commands::changeFileSettings(
            fileno, comSettings, accessRights, sdm, tmcLimit, uid, readCtr, readCtrLimit,
            encFileData, ascii, sdmAccessRights, uidOffset, readCtrOffset, piccDataOffset,
            macInputOffset, encOffset, encLength, macOffset, readCtrLimitValue, true);
    }
};

/// A card whose file 2 has the settings that writeSDMFile() writes.
class SettingsCard : public ISO7816ReaderCardAdapter
{
  public:
    ByteVector sendCommand(const ByteVector &, long) override
    {
        return BufferHelper::fromHexString(
            "00" "40" "00E0" "000100" "C1" "FE21" "280000" "070000" "4B0000" "9100");
    }
};

std::shared_ptr<Key> nullKey()
{
    return std::make_shared<AES128Key>(ByteVector(16, 0x00));
}

class EV3SDM : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        commands_->setReaderCardAdapter(card_);
        chip_->setCommands(commands_);
        commands_->setChip(chip_);
    }

    std::shared_ptr<DESFireEV3Chip> chip_          = std::make_shared<DESFireEV3Chip>();
    std::shared_ptr<RecordingCard> card_           = std::make_shared<RecordingCard>();
    std::shared_ptr<PlainEV3Commands> commands_    = std::make_shared<PlainEV3Commands>();
    const std::vector<DESFireAccessRights> rights_ = {{AR_FREE, AR_KEY0, AR_KEY0, AR_KEY0}};
};
}

TEST_F(EV3SDM, SettingsWithEncryptedPICCDataAndFileData)
{
    commands_->changeFileSettings(2, CM_PLAIN, rights_, true, 0, true, true, true, true, true,
                                  {AR_KEY2, AR_KEY1, AR_NEVER, AR_KEY3}, 0x111111, 0x222222,
                                  0x0A0B0C, 0x010203, 0x040506, 0x000020, 0x070809, 0x0D0E0F);
    ASSERT_EQ(1u, card_->apdus.size());
    EXPECT_EQ("905F000019024000E0F1F3210C0B0A0302010605042000000908070F0E0D00", card_->apdus[0]);
}

TEST_F(EV3SDM, SettingsWithPlainUIDAndCounter)
{
    commands_->changeFileSettings(2, CM_PLAIN, rights_, true, 0x01020304, true, true, false,
                                  false, true, {AR_FREE, AR_KEY1, AR_NEVER, AR_FREE}, 0x20,
                                  0x35, 0x99, 0x07, 0, 0, 0x43, 0);
    ASSERT_EQ(1u, card_->apdus.size());
    EXPECT_EQ("905F000017026000E0C1FEE12000003500000700004300000403020100", card_->apdus[0]);
}

TEST_F(EV3SDM, SettingsWithoutSDM)
{
    commands_->changeFileSettings(3, CM_ENCRYPT, {rights_[0], rights_[0]}, false, 0, true, true,
                                  true, true, true, rights_[0], 1, 2, 3, 4, 5, 6, 7, 8);
    ASSERT_EQ(1u, card_->apdus.size());
    EXPECT_EQ("905F000007038300E00100E000", card_->apdus[0]);
}

TEST_F(EV3SDM, NFCServiceWritesTheURLAndItsSettings)
{
    DESFireEV3NFCTag4CardService service(chip_);

    service.writeSDMFile("https://choose.url.com/ntag424", "", "e", "", "c");
    ASSERT_EQ(4u, card_->apdus.size()); // Select, two parts of the message, settings
    EXPECT_EQ("905F000010024000E0C1FE212800000700004B000000", card_->apdus[3]);

    card_->apdus.clear();
    service.writeSDMFile("https://a.fr/?x=1&", "u", "", "n", "c");
    const std::vector<std::string> expected = {
        "00A4000002E104",
        "00D60000340043D1013F550068747470733A2F2F612E66722F3F783D3126753D30303030303030303030303030"
        "30266E3D3030303030302663",
        "00D60034113D30303030303030303030303030303030",
        "905F000013024000E0C1FEE11B00002C000007000035000000"};
    EXPECT_EQ(expected, card_->apdus);
}

TEST(SDMSettings, RoundTripOfTheAccessRightsWithGetFileSettings)
{
    // UID and counter encrypted by key 2, MAC with key 1: only one offset before the MAC ones.
    auto card = std::make_shared<SettingsCard>();
    DESFireEV3ISO7816Commands commands;
    auto chip = std::make_shared<DESFireEV3Chip>();
    commands.setChip(chip);
    commands.setReaderCardAdapter(card);

    const auto settings = commands.getFileSettings(2);
    const auto &sdm     = settings.type.dataFile.sdm;
    EXPECT_TRUE(sdm.hasPiccDataOffset);
    EXPECT_FALSE(sdm.hasVcuidOffset);
    EXPECT_FALSE(sdm.hasSdmReadCounterOffset);
    EXPECT_TRUE(sdm.hasSdmMacInputOffset);
    EXPECT_TRUE(sdm.hasSdmMacOffset);
    EXPECT_EQ(0x28, sdm.piccDataOffset[0]);
    EXPECT_EQ(0x07, sdm.sdmMacInputOffset[0]);
    EXPECT_EQ(0x4B, sdm.sdmMacOffset[0]);
}

// The examples of NXP AN12196, all with null keys.

TEST(SDMVerification, MACOnly)
{
    const auto data = SecureDynamicMessaging::decryptPICCData(
        nullKey(), BufferHelper::fromHexString("EF963FF7828658A599F3041510671E88"));
    EXPECT_EQ("04DE5F1EACC040", BufferHelper::getHex(data.uid));
    EXPECT_TRUE(data.hasReadCounter);
    EXPECT_EQ(0x3Du, data.readCounter);
    EXPECT_EQ("94EED9EE65337086", BufferHelper::getHex(SecureDynamicMessaging::computeMAC(
                                      nullKey(), data, ByteVector())));
}

TEST(SDMVerification, MACOfTheFileData)
{
    const auto data = SecureDynamicMessaging::decryptPICCData(
        nullKey(), BufferHelper::fromHexString("FD91EC264309878BE6345CBE53BADF40"));
    EXPECT_EQ("04958CAA5C5E80", BufferHelper::getHex(data.uid));
    EXPECT_EQ(8u, data.readCounter);
    const std::string input = "CEE9A53E3E463EF1F459635736738962&cmac=";
    EXPECT_EQ("ECC1E7F6C6C73BF6",
              BufferHelper::getHex(SecureDynamicMessaging::computeMAC(
                  nullKey(), data, ByteVector(input.begin(), input.end()))));
}

TEST(SDMVerification, EncryptedFileData)
{
    const auto data = SecureDynamicMessaging::decryptPICCData(
        nullKey(), BufferHelper::fromHexString("FDE4AFA99B5C820A2C1BB0F1C792D0EB"));
    EXPECT_EQ(1u, data.readCounter);
    EXPECT_EQ(ByteVector(16, 'x'),
              SecureDynamicMessaging::decryptFileData(
                  nullKey(), data,
                  BufferHelper::fromHexString("94592FDE69FA06E8E3B6CA686A22842B")));
}

TEST(SDMVerification, RefusesAnInvalidPICCData)
{
    EXPECT_THROW(SecureDynamicMessaging::decryptPICCData(nullKey(), ByteVector(15)),
                 LibLogicalAccessException);
    EXPECT_THROW(SecureDynamicMessaging::decryptPICCData(nullptr, ByteVector(16)),
                 LibLogicalAccessException);
    EXPECT_THROW(SecureDynamicMessaging::decryptPICCData(nullKey(), ByteVector(16)),
                 LibLogicalAccessException);
}

TEST(SDMVerification, VerifiesTheURLWithEncryptedPICCData)
{
    const SDMUriParameters names;
    const std::string start =
        "https://a.fr/?picc=EF963FF7828658A599F3041510671E88&mac=";
    SDMPICCData expected;
    expected.uid            = BufferHelper::fromHexString("04DE5F1EACC040");
    expected.hasReadCounter = true;
    expected.readCounter    = 0x3D;
    const std::string mac   = BufferHelper::getHex(SecureDynamicMessaging::computeMAC(
        nullKey(), expected, ByteVector(start.begin(), start.end())));

    SDMPICCData read;
    ASSERT_TRUE(
        SecureDynamicMessaging::verifyUri(start + mac, names, nullKey(), nullKey(), read));
    EXPECT_EQ(expected.uid, read.uid);
    EXPECT_EQ(0x3Du, read.readCounter);

    SDMPICCData untouched;
    std::string changed = start + mac;
    changed[8]          = 'b'; // The host is authenticated too
    EXPECT_FALSE(SecureDynamicMessaging::verifyUri(changed, names, nullKey(), nullKey(), untouched));
    for (const std::string &uri :
         {start, start + "00", start + "0000000000000000", start + "zz" + mac.substr(2),
          std::string("mac="), std::string(), "https://a.fr/?mac=" + mac,
          "https://a.fr/?picc=00000000000000000000000000000000&mac=" + mac})
        EXPECT_FALSE(SecureDynamicMessaging::verifyUri(uri, names, nullKey(), nullKey(), untouched))
            << uri;
    EXPECT_TRUE(untouched.uid.empty());
}

TEST(SDMVerification, VerifiesTheURLWithTheUIDInClear)
{
    SDMUriParameters names;
    names.uid         = "u";
    names.piccData    = "";
    names.readCounter = "n";
    names.mac         = "c";
    // In clear the counter starts with its most significant byte.
    const std::string start = "https://a.fr/?x=1&u=04DE5F1EACC040&n=00013D&c=";
    SDMPICCData expected;
    expected.uid            = BufferHelper::fromHexString("04DE5F1EACC040");
    expected.hasReadCounter = true;
    expected.readCounter    = 0x13D;
    const std::string mac   = BufferHelper::getHex(SecureDynamicMessaging::computeMAC(
        nullKey(), expected, ByteVector(start.begin(), start.end())));

    SDMPICCData read;
    ASSERT_TRUE(SecureDynamicMessaging::verifyUri(start + mac, names, nullptr, nullKey(), read));
    EXPECT_EQ(expected.uid, read.uid);
    EXPECT_EQ(0x13Du, read.readCounter);
}

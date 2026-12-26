/**
 * NTAG 424 DNA and DESFire Light. The secure messaging is compared with the examples of NXP
 * AN12196 (NTAG 424 DNA features and hints): no real card was available.
 */

#include "scripted_card.hpp"

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireaccessinfo.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelightchip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelocation.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirestoragecardservice.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntag424dnachip.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntagdnanfctag4cardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfirelightiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/ntag424dnaiso7816commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/cardprobes/pcsccardprobe.hpp>

using namespace logicalaccess;

namespace
{
const std::string SELECT_NTAG  = "00A4040C07D2760000850101";
const std::string SELECT_LIGHT = "00A4040C10A00000039656434103F015400000000B";

ByteVector hex(const std::string &text)
{
    return BufferHelper::fromHexString(text);
}

std::shared_ptr<DESFireKey> aesKey(const std::string &value, unsigned char version = 0)
{
    auto key = std::make_shared<DESFireKey>();
    key->setKeyType(DF_KEY_AES);
    key->setData(hex(value));
    key->setKeyVersion(version);
    return key;
}

template <typename ChipType, typename CommandsType>
class FixedAppCard : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        card_->setResultChecker(std::make_shared<DESFireISO7816ResultChecker>());
        commands_->setReaderCardAdapter(card_);
        commands_->setChip(chip_);
        chip_->setCommands(commands_);
    }

    std::shared_ptr<DESFireEV2Crypto> crypto()
    {
        return std::dynamic_pointer_cast<DESFireEV2Crypto>(chip_->getCrypto());
    }

    /// As after an authentication: its random numbers are not under control.
    void openSession(unsigned char keyno, const std::string &encKey, const std::string &macKey,
                     const std::string &ti, std::uint16_t counter)
    {
        const auto state       = crypto();
        state->selectApplication(DESFIRE_FIXED_APPLICATION_AID);
        state->initializeSecureMessagingState();
        state->d_sessionKey    = hex(encKey);
        state->d_macSessionKey = hex(macKey);
        state->setTI(hex(ti));
        state->setCmdCtr(counter);
        state->d_auth_method  = CM_EV2;
        state->d_currentKeyNo = keyno;
        state->d_mac_size     = 8;
    }

    std::shared_ptr<ChipType> chip_         = std::make_shared<ChipType>();
    std::shared_ptr<CommandsType> commands_ = std::make_shared<CommandsType>();
    std::shared_ptr<ScriptedCard> card_     = std::make_shared<ScriptedCard>();
};

using NTAG424DNA   = FixedAppCard<NTAG424DNAChip, NTAG424DNAISO7816Commands>;
using DESFireLight = FixedAppCard<DESFireLightChip, DESFireLightISO7816Commands>;

PCSCCardProbe::DESFireVersionInfo version(int type, int subtype, int major, int storage,
                                          int software)
{
    PCSCCardProbe::DESFireVersionInfo info;
    info.hardwareType         = type;
    info.hardwareSubtype      = subtype;
    info.hardwareMajorVersion = major;
    info.hardwareStorageSize  = storage;
    info.softwareMajorVersion = software;
    return info;
}
}

TEST(DESFireFamilyDetection, CardTypeFromTheVersion)
{
    const auto type = &PCSCCardProbe::desfire_card_type;
    EXPECT_EQ("DESFireEV1", type(version(0x01, 0x01, 0x01, 0x18, 1)));
    EXPECT_EQ("DESFireEV2", type(version(0x01, 0x01, 0x12, 0x18, 2)));
    EXPECT_EQ("DESFireEV3", type(version(0x01, 0x01, 0x33, 0x18, 3)));
    EXPECT_EQ("DUOX", type(version(0x01, 0x01, 0xA0, 0x18, 0)));
    // With random identifier or mandatory proximity check, only the software is known
    EXPECT_EQ("DESFireEV2", type(version(-1, -1, -1, -1, 2)));
    EXPECT_EQ("", type(PCSCCardProbe::DESFireVersionInfo()));

    EXPECT_EQ("NTAG424DNA", type(version(0x04, 0x02, 0x30, 0x11, 1)));
    EXPECT_EQ("NTAG424DNATT", type(version(0x04, 0x08, 0x30, 0x11, 1)));
    EXPECT_EQ("NTAG424DNATT", type(version(0x04, 0x88, 0x30, 0x11, 2)));
    EXPECT_EQ("", type(version(0x04, 0x02, 0x10, 0x0F, 1))); // NTAG 413 DNA
    EXPECT_EQ("DESFireLight", type(version(0x08, 0x01, 0x30, 0x13, 0)));
}

TEST_F(NTAG424DNA, SelectsTheApplicationByItsName)
{
    card_->expect(SELECT_NTAG, "9000");
    commands_->selectApplication(DESFIRE_FIXED_APPLICATION_AID);
    EXPECT_EQ(DESFIRE_FIXED_APPLICATION_AID, crypto()->d_currentAid);
    card_->expect("00A4040C07D2760000850100", "9000");
    commands_->selectApplication(0);
    EXPECT_EQ(0u, crypto()->d_currentAid);
    EXPECT_THROW(commands_->selectApplication(2), LibLogicalAccessException);
    EXPECT_THROW(commands_->selectApplication(1, 2), LibLogicalAccessException);
}

TEST_F(NTAG424DNA, WritesInFullMode)
{
    openSession(3, "7A93D6571E4B180FCA6AC90C9A7488D4", "FC4AF159B62E549B5812394CAB1918CC",
                "7614281A", 0);
    card_->expect("908D00001F030000000A00006B5E6804909962FC4E3FF5522CF0F8436C0C53315B9C73AA00",
                  "C26D236E4A7C046D9100");
    commands_->writeData(3, 0, hex("0102030405060708090A"), CM_ENCRYPT);
    EXPECT_EQ(1, crypto()->getCmdCtr());
}

TEST_F(NTAG424DNA, WritesALongFrameAtOnce)
{
    openSession(0, "1309C877509E5A215007FF0ED19CA564", "4C6626F5E72EA694202139295C7A7FC7",
                "9D00C4DF", 0);
    // The example of NXP announces 0x80 bytes in the command, and 0x53 in its explanations.
    ByteVector data = hex("0051D1014D550463686F6F73652E75726C2E636F6D2F6E7461673432343F653D");
    data.insert(data.end(), 32, '0');
    data.insert(data.end(), {'&', 'c', '='});
    data.insert(data.end(), 16, '0');
    data.resize(0x80, 0x00);
    card_->expect(
        "908D00009F02000000800000421C73A27D827658AF481FDFF20A5025B559D0E3AA21E58D347F343CFFC768BF"
        "E596C706BC00F2176781D4B0242642A0FF5A42C461AAF894D9A1284B8C76BCFA658ACD40555D362E08DB15CF"
        "421B51283F9064BCBE20E96CAE545B407C9D651A3315B27373772E5DA2367D2064AE054AF996C6F1F669170F"
        "A88CE8C4E3A4A7BBBEF0FD971FF532C3A802AF745660F2B4D1D9A8499661EBF300",
        "FC222E5F7A5424529100");
    commands_->writeData(2, 0, data, CM_ENCRYPT);
}

TEST_F(NTAG424DNA, EnablesSDM)
{
    openSession(0, "1309C877509E5A215007FF0ED19CA564", "4C6626F5E72EA694202139295C7A7FC7",
                "9D00C4DF", 1);
    SDMConfiguration sdm;
    sdm.mirrorUID         = true;
    sdm.mirrorReadCounter = true;
    sdm.metaReadKey       = AR_KEY2;
    sdm.fileReadKey       = AR_KEY1;
    sdm.counterReadKey    = AR_KEY1;
    sdm.piccDataOffset    = 0x20;
    sdm.macInputOffset    = 0x43;
    sdm.macOffset         = 0x43;
    card_->expect("905F0000190261B6D97903566E84C3AE5274467E89EAD799B7C1A0EF7A0400",
                  "57BFF87B1241E93D9100");
    commands_->changeFileSettings(NTAGDNA_NDEF_FILE, CM_PLAIN, {AR_FREE, AR_KEY0, AR_KEY0, AR_KEY0},
                                  sdm);
}

TEST_F(NTAG424DNA, ChangesTheKeys)
{
    openSession(0, "4CF3CB41A22583A61E89B158D252FC53", "5529860B2FC5FB6154B7F28361D30BF9",
                "7614281A", 2);
    crypto()->setKey(DESFIRE_FIXED_APPLICATION_AID, 0, 2, aesKey(std::string(32, '0')));
    crypto()->setKey(DESFIRE_FIXED_APPLICATION_AID, 0, 0, aesKey(std::string(32, '0')));

    card_->expect("90C4000029022CF362B7BF4311FF3BE1DAA295E8C68DE09050560D19B9E16C2393AE9CD1FAC75D"
                  "0CE20BCD1D06E600",
                  "203BB55D1089D5879100");
    commands_->changeKey(2, aesKey("F3847D627727ED3BC9C4CC050489B966", 1));
    // The key of the session: no MAC in the answer, as the session ends.
    card_->expect("90C400002900C0EB4DEEFEDDF0B513A03A95A75491818580503190D4D05053FF75668A01D6FDA6"
                  "610234BDED643200",
                  "9100");
    commands_->changeKey(0, aesKey("5004BF991F408672B1EF00F08F9E8647", 1));
}

TEST_F(NTAG424DNA, GetsTheRealUID)
{
    openSession(0, "2B4D963C014DC36F24F69A50A394F875", "379D32130CE61705DD5FD8C36B95D764",
                "DF055522", 0);
    card_->expect("90510000088E2C155ADDA99BE300",
                  "70756055688505B52A5E26E59E329CD6595F672298EA41B79100");
    EXPECT_EQ(hex("04958CAA5C5E80"), commands_->getCardUID());
}

TEST_F(NTAG424DNA, EnablesTheRandomID)
{
    EXPECT_THROW(commands_->enableRandomID(), LibLogicalAccessException); // Not authenticated
    openSession(0, "7951A705F47F3C29B596454DC1490383", "FE4EDBF46536557E304682F33E63A84F",
                "D779B1D0", 0);
    card_->expect("905C000019008EA0138A7AF6FC8E99DF2A3A305602C43A7A3C9228C3134A00",
                  "86044208CAD1676A9100");
    commands_->enableRandomID();
}

TEST_F(NTAG424DNA, RefusesAnAnswerWithAWrongMAC)
{
    openSession(3, "7A93D6571E4B180FCA6AC90C9A7488D4", "FC4AF159B62E549B5812394CAB1918CC",
                "7614281A", 0);
    card_->expect("908D00001F030000000A00006B5E6804909962FC4E3FF5522CF0F8436C0C53315B9C73AA00",
                  "C26D236E4A7C046C9100");
    EXPECT_THROW(commands_->writeData(3, 0, hex("0102030405060708090A"), CM_ENCRYPT),
                 LibLogicalAccessException);
}

TEST_F(NTAG424DNA, VerifiesTheOriginalitySignature)
{
    const std::string signature = "D1940D17CFEDA4BFF80359AB975F9F6514313E8F90C1D3CAAF5941AD744A1C"
                                  "DF9A83F883CAFE0FE95D1939B1B7E47113993324473B785D21";
    chip_->setChipIdentifier(hex("04518DFAA96180"));
    card_->expect("903C0000010000", signature + "9190");
    EXPECT_TRUE(commands_->performECCOriginalityCheck());
    chip_->setChipIdentifier(hex("04518DFAA96181"));
    card_->expect("903C0000010000", signature + "9190");
    EXPECT_FALSE(commands_->performECCOriginalityCheck());
}

TEST_F(NTAG424DNA, ReadsTheTagTamperStatusWithoutAuthentication)
{
    card_->expect("90F7000000", "434F9100");
    const auto status = commands_->getTagTamperStatus();
    EXPECT_EQ(TagTamperState::Closed, status.permanent);
    EXPECT_EQ(TagTamperState::Opened, status.current);
    card_->expect("90F7000000", "43009100");
    EXPECT_THROW(commands_->getTagTamperStatus(), LibLogicalAccessException);
}

TEST_F(NTAG424DNA, ReadsTheCounterWithoutAuthentication)
{
    card_->expect("90F60000010200", "07010000009100");
    EXPECT_EQ(0x107u, commands_->getSDMReadCounter(2));
}

TEST_F(NTAG424DNA, ReadsTheWholeFileInSeveralCommands)
{
    // In MAC mode, but not authenticated: the card answers in clear
    card_->expect("90F50000010200", "000100E00001009100");
    card_->expect("90AD00000702000000E0000000", std::string(2 * 224, '1') + "9100");
    card_->expect("90AD00000702E0000020000000", std::string(2 * 32, '2') + "9100");
    const ByteVector data = commands_->readData(2, 0, 0, CM_MAC);
    ASSERT_EQ(256u, data.size());
    EXPECT_EQ(0x11, data[223]);
    EXPECT_EQ(0x22, data[224]);
}

TEST_F(NTAG424DNA, NFCServiceWritesAndReadsTheMessage)
{
    const auto service =
        std::dynamic_pointer_cast<NFCTagCardService>(chip_->getService(CST_NFC_TAG));
    ASSERT_NE(nullptr, service);

    card_->expect(SELECT_NTAG, "9000");
    card_->expect("00A4000002E104", "9000");
    card_->expect("00D600000B0009D1010555046C6C612F", "9000");
    const auto message = std::make_shared<NdefMessage>();
    message->addUriRecord("lla/", HTTPS);
    service->writeNDEF(message);

    card_->expect(SELECT_NTAG, "9000");
    card_->expect("00A4040007D2760000850101", "9000");
    card_->expect("00A4000002E104", "9000");
    card_->expect("00B0000002", "00099000");
    card_->expect("00B0000209", "D1010555046C6C612F9000");
    const auto read = service->readNDEF();
    ASSERT_EQ(1u, read->getRecordCount());
}

TEST_F(NTAG424DNA, StorageServiceReadsAFreeFile)
{
    const auto service =
        std::dynamic_pointer_cast<StorageCardService>(chip_->getService(CST_STORAGE));
    ASSERT_NE(nullptr, service);
    const auto location  = std::dynamic_pointer_cast<DESFireLocation>(chip_->createLocation());
    location->file       = 2;
    EXPECT_EQ(DESFIRE_FIXED_APPLICATION_AID, location->aid);

    card_->expect(SELECT_NTAG, "9000");
    card_->expect("90F50000010200", "000000E00001009100");
    card_->expect("90AD0000070200000004000000", "010203049100");
    EXPECT_EQ(hex("01020304"), service->readData(location, nullptr, 4, CB_DEFAULT));

    card_->expect(SELECT_NTAG, "9000");
    card_->expect("90F50000010200", "0000E0EE0001009100");
    card_->expect("908D000009020000000200000A0B00", "9100");
    service->writeData(location, nullptr, nullptr, hex("0A0B"), CB_DEFAULT);
    EXPECT_THROW(std::dynamic_pointer_cast<DESFireStorageCardService>(service)->erase(),
                 LibLogicalAccessException);
}

TEST_F(DESFireLight, SelectsTheApplicationByItsName)
{
    card_->expect(SELECT_LIGHT, "9000");
    commands_->selectApplication(DESFIRE_FIXED_APPLICATION_AID);
}

TEST_F(DESFireLight, VerifiesTheOriginalitySignature)
{
    // NXP AN12343
    chip_->setChipIdentifier(hex("045A115A346180"));
    card_->expect("903C0000010000",
                  "1CA298FC3F0F04A329254AC0DF7A3EB8E756C076CD1BAAF47B8BBA6DCD78BCC64DFD3E80E679D9A6"
                  "63CAE9E4D4C2C77023077CC549CE4A619190");
    EXPECT_TRUE(commands_->performECCOriginalityCheck());
}

TEST_F(DESFireLight, TheTransactionMACUsesTheInstructionsOfTheCard)
{
    commands_->configureTransactionMAC(ByteVector(16), ByteVector(7), 0x0F);
    card_->expect("908D000009000000000200000A0B00", "9100");
    commands_->writeData(0, 0, hex("0A0B"), CM_PLAIN);
    EXPECT_EQ(hex("8D0000000002000000000000000000000A0B0000000000000000000000000000"),
              commands_->getTransactionMACInput());
    commands_->resetTransactionMACInput();

    const std::string record(32, 'A');
    card_->expect("90BA00001A01000000000000100000" + record + "00", "9100");
    commands_->updateRecord(1, 0, 0, hex(record), CM_PLAIN);
    EXPECT_EQ(hex("BA010000000000001000000000000000" + record),
              commands_->getTransactionMACInput());
}

TEST_F(DESFireLight, ChecksTheOneTimeSettings)
{
    EXPECT_THROW(commands_->renameApplication(ByteVector(), 0x1234), LibLogicalAccessException);
    EXPECT_THROW(commands_->renameApplication(ByteVector(17), 0x1234), LibLogicalAccessException);
    EXPECT_THROW(commands_->renameApplication(ByteVector(5), 0x3F00), LibLogicalAccessException);
    EXPECT_THROW(commands_->renameFiles({}), LibLogicalAccessException);
    EXPECT_THROW(commands_->renameFiles({{0, 1, 0x1234}, {4, 5, 0}}), LibLogicalAccessException);
    EXPECT_THROW(commands_->configureValueFile({3, 10, 5, 7, false, false}),
                 LibLogicalAccessException);
}

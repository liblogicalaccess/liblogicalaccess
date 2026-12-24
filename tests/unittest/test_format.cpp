#include "logicalaccess/dynlibrary/idynlibrary.hpp"
#include "logicalaccess/dynlibrary/librarymanager.hpp"
#include "logicalaccess/readerproviders/readerconfiguration.hpp"
#include "logicalaccess/services/storage/storagecardservice.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand26format.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand37format.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/numberdatafield.hpp"
#include "logicalaccess/readerproviders/serialportdatatransport.hpp"
#include "logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand34format.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand34withfacilityformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand37withfacilityformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand37withfacilityrightparity2format.hpp"
#include "logicalaccess/services/accesscontrol/formats/asciiformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/bariumferritepcscformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/wiegand35format.hpp"
#include "logicalaccess/services/accesscontrol/formats/dataclockformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/fascn200bitformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/getronik40bitformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/hidhoneywell40bitformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/rawformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/customformat.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/binarydatafield.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/paritydatafield.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/checksumdatafield.hpp"
#include "logicalaccess/bufferhelper.hpp"
#include "logicalaccess/myexception.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/stringdatafield.hpp"
#include "logicalaccess/services/accesscontrol/formats/customformat/tlvdatafield.hpp"
#include "logicalaccess/services/accesscontrol/encodings/bigendiandatarepresentation.hpp"
#include "logicalaccess/services/accesscontrol/encodings/littleendiandatarepresentation.hpp"
#include "logicalaccess/services/accesscontrol/encodings/nodatarepresentation.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/services/accesscontrol/encodings/bcdnibbledatatype.hpp>
#include <logicalaccess/services/accesscontrol/encodings/binarydatatype.hpp>

using namespace logicalaccess;

TEST(test_format_utils, test_format_wiegand26)
{
    auto formatWiegand26 = std::make_shared<Wiegand26Format>();
    formatWiegand26->setUid(1000);
    formatWiegand26->setFacilityCode(67);
    std::vector<unsigned char> formatBuf = formatWiegand26->getLinearData();
    auto result = std::vector<unsigned char>({0xa1, 0x81, 0xf4, 0x40});
    ASSERT_EQ(formatBuf, result);
    formatWiegand26 = std::make_shared<Wiegand26Format>();
    formatWiegand26->setLinearData(result);
    ASSERT_EQ(formatWiegand26->getUid(), 1000);
    ASSERT_EQ(formatWiegand26->getFacilityCode(), 67);
}

TEST(test_format_utils, test_format_wiegand37)
{
    auto formatWiegand37 = std::make_shared<Wiegand37Format>();
    formatWiegand37->setUid(98765);
    auto formatBuf = formatWiegand37->getLinearData();
    auto result    = std::vector<unsigned char>({0x00, 0x00, 0x18, 0x1c, 0xd8});
    ASSERT_EQ(formatBuf, result);
    formatWiegand37 = std::make_shared<Wiegand37Format>();
    formatWiegand37->setLinearData(result);
    ASSERT_EQ(formatWiegand37->getUid(), 98765);
}

TEST(test_format_utils, test_format_wiegand34)
{
    auto formatWiegand34 = std::make_shared<Wiegand34Format>();
    formatWiegand34->setUid(9865);
    auto formatBuf = formatWiegand34->getLinearData();
    auto result    = std::vector<unsigned char>({0x00, 0x00, 0x13, 0x44, 0xc0});
    ASSERT_EQ(formatBuf, result);
    formatWiegand34 = std::make_shared<Wiegand34Format>();
    formatWiegand34->setLinearData(result);
    ASSERT_EQ(formatWiegand34->getUid(), 9865);
}

TEST(test_format_utils, test_format_wiegand34WithFacilityFormat)
{
    auto formatWiegand34F = std::make_shared<Wiegand34WithFacilityFormat>();
    formatWiegand34F->setUid(9765);
    formatWiegand34F->setFacilityCode(89);
    auto formatBuf = formatWiegand34F->getLinearData();
    auto result    = std::vector<unsigned char>({0x00, 0x2c, 0x93, 0x12, 0xc0});
    ASSERT_EQ(formatBuf, result);
    formatWiegand34F = std::make_shared<Wiegand34WithFacilityFormat>();
    formatWiegand34F->setLinearData(result);
    ASSERT_EQ(formatWiegand34F->getUid(), 9765);
    ASSERT_EQ(formatWiegand34F->getFacilityCode(), 89);
}

TEST(test_format_utils, test_format_wiegand37WithFacilityFormat)
{

    auto formatWiegand37F = std::make_shared<Wiegand37WithFacilityFormat>();
    formatWiegand37F->setUid(95265);
    formatWiegand37F->setFacilityCode(15);
    auto formatBuf = formatWiegand37F->getLinearData();
    auto result    = std::vector<unsigned char>({0x00, 0x07, 0x97, 0x42, 0x10});
    ASSERT_EQ(formatBuf, result);
    formatWiegand37F = std::make_shared<Wiegand37WithFacilityFormat>();
    formatWiegand37F->setLinearData(result);
    ASSERT_EQ(formatWiegand37F->getUid(), 95265);
    ASSERT_EQ(formatWiegand37F->getFacilityCode(), 15);
}

TEST(test_format_utils, test_format_wiegand37WithFacilityRightParity2Format)
{

    auto formatWiegand37F2F = std::make_shared<Wiegand37WithFacilityRightParity2Format>();
    formatWiegand37F2F->setUid(75265);
    formatWiegand37F2F->setFacilityCode(85);
    auto formatBuf = formatWiegand37F2F->getLinearData();
    auto result    = std::vector<unsigned char>({0x80, 0x2a, 0xa4, 0xc0, 0x30});
    ASSERT_EQ(formatBuf, result);
    formatWiegand37F2F = std::make_shared<Wiegand37WithFacilityRightParity2Format>();
    formatWiegand37F2F->setLinearData(result);
    ASSERT_EQ(formatWiegand37F2F->getUid(), 75265);
    ASSERT_EQ(formatWiegand37F2F->getFacilityCode(), 85);
}


TEST(test_format_utils, test_format_ASCIIFormat)
{

    auto formatASCII    = std::make_shared<ASCIIFormat>();
    std::string message = "I am locking at you from a RFID distance !";
    formatASCII->setASCIIValue(message);
    formatASCII->setASCIILength(static_cast<unsigned int>(message.size() + 10));
    auto formatBuf = formatASCII->getLinearData();
    auto result    = std::vector<unsigned char>(message.begin(), message.end());
    for (int x = 0; x < 10; ++x)
        result.push_back(' ');
    ASSERT_EQ(formatBuf, result);
    formatASCII = std::make_shared<ASCIIFormat>();
    formatASCII->setASCIILength(static_cast<unsigned int>(message.size() + 10));
    formatASCII->setLinearData(result);
    ASSERT_EQ(formatASCII->getASCIIValue(), message);
}

TEST(test_format_utils, test_format_Wiegand35format)
{
    auto formatWiegand35 = std::make_shared<Wiegand35Format>();
    formatWiegand35->setUid(39248);
    formatWiegand35->setCompanyCode(235);
    auto formatBuf = formatWiegand35->getLinearData();
    auto result    = std::vector<unsigned char>({0xc3, 0xac, 0x26, 0x54, 0x20});
    ASSERT_EQ(formatBuf, result);
    formatWiegand35 = std::make_shared<Wiegand35Format>();
    formatWiegand35->setLinearData(result);
    ASSERT_EQ(formatWiegand35->getUid(), 39248);
    ASSERT_EQ(formatWiegand35->getCompanyCode(), 235);
}

TEST(test_format_utils, test_format_DataClockFormat)
{
    auto formatDataClock = std::make_shared<DataClockFormat>();
    formatDataClock->setUid(974641);
    auto formatBuf = formatDataClock->getLinearData();
    auto result    = std::vector<unsigned char>({0x00, 0x97, 0x46, 0x41, 0xd0});
    ASSERT_EQ(formatBuf, result);
    formatDataClock = std::make_shared<DataClockFormat>();
    formatDataClock->setLinearData(result);
    ASSERT_EQ(formatDataClock->getUid(), 974641);
}

TEST(test_format_utils, test_format_RawFormat)
{
    auto formatRaw = std::make_shared<RawFormat>();
    auto rawData = ByteVector({0x89, 0x59, 0x48, 0x48, 0x56, 0x48, 0x35, 0x48, 0x78, 0x99,
                               0x15, 0x54, 0x36, 0x75, 0x12});
    formatRaw->setRawData(rawData);
    auto formatBuf = formatRaw->getLinearData();
    ASSERT_EQ(formatBuf, rawData);
    formatRaw   = std::make_shared<RawFormat>();
    auto result = rawData;
    formatRaw->setLinearData(result);
    auto resultRawData = formatRaw->getRawData();
    ASSERT_EQ(resultRawData, rawData);
}

TEST(test_format_utils, test_format_BariumFerritePCSCFormat)
{
    auto formatBariumFerritePCSC = std::make_shared<BariumFerritePCSCFormat>();
    formatBariumFerritePCSC->setUid(46417);
    formatBariumFerritePCSC->setFacilityCode(156);
    auto formatBuf = formatBariumFerritePCSC->getLinearData();
    auto result    = std::vector<unsigned char>({0xf0, 0x9c, 0xb5, 0x51, 0x88});
    ASSERT_EQ(formatBuf, result);
    formatBariumFerritePCSC = std::make_shared<BariumFerritePCSCFormat>();
    formatBariumFerritePCSC->setLinearData(result);
    ASSERT_EQ(formatBariumFerritePCSC->getUid(), 46417);
    ASSERT_EQ(formatBariumFerritePCSC->getFacilityCode(), 156);
}

TEST(test_format_utils, test_format_Getronik40BitFormat)
{
    auto formatGetronik40 = std::make_shared<Getronik40BitFormat>();
    formatGetronik40->setUid(5671);
    formatGetronik40->setField(5671);
    auto formatBuf = formatGetronik40->getLinearData();
    auto result    = std::vector<unsigned char>({0x2e, 0x16, 0x27, 0x58, 0x9f});
    ASSERT_EQ(formatBuf, result);
    formatGetronik40 = std::make_shared<Getronik40BitFormat>();
    formatGetronik40->setLinearData(result);
    ASSERT_EQ(formatGetronik40->getUid(), 5671);
    ASSERT_EQ(formatGetronik40->getField(), 5671);
}

TEST(test_format_utils, test_format_HIDHoneywell40Bit)
{

    auto formatHIDHoneywell40Bit = std::make_shared<HIDHoneywell40BitFormat>();
    formatHIDHoneywell40Bit->setUid(17866);
    formatHIDHoneywell40Bit->setFacilityCode(895);
    auto formatBuf = formatHIDHoneywell40Bit->getLinearData();
    auto result    = std::vector<unsigned char>({0xf3, 0x7f, 0x45, 0xca, 0x03});
    ASSERT_EQ(formatBuf, result);
    formatHIDHoneywell40Bit = std::make_shared<HIDHoneywell40BitFormat>();
    formatHIDHoneywell40Bit->setLinearData(result);
    ASSERT_EQ(formatHIDHoneywell40Bit->getUid(), 17866);
    ASSERT_EQ(formatHIDHoneywell40Bit->getFacilityCode(), 895);
}

TEST(test_format_utils, test_format_FASCN200BitFormat)
{

    // Currently not working because we use BCDNibbleDataType (4bits)
    // with parity offset 4 when FASCN200 use parity at bit 5 (outside the BCDN)
    auto formatFASCN200 = std::make_shared<FASCN200BitFormat>();
    formatFASCN200->setAgencyCode(32);
    formatFASCN200->setSystemCode(1);
    formatFASCN200->setUid(92446);
    formatFASCN200->setSerieCode(0);
    formatFASCN200->setCredentialCode(1);
    formatFASCN200->setPersonIdentifier(1112223333);
    formatFASCN200->setOrganizationalCategory(OC_FEDERAL_GOVERNMENT_AGENCY);
    formatFASCN200->setOrganizationalIdentifier(1223);
    formatFASCN200->setPOACategory(POA_CIVIL);
    auto formatBuf = formatFASCN200->getLinearData();
    auto result    = std::vector<unsigned char>(
        {0xD0, 0x43, 0x94, 0x58, 0x21, 0x0C, 0x2C, 0x19, 0xA0, 0x84, 0x6D, 0x83, 0x68,
         0x5A, 0x10, 0x82, 0x10, 0x8C, 0xE7, 0x39, 0x84, 0x10, 0x8C, 0xA3, 0xF5});
    /*
     * We currently calcul the wrong LRC.... have to found how to do it
     * if (!std::equal(formatBuf.begin(), formatBuf.end(), result.begin()))
         THROW_EXCEPTION_WITH_LOG(std::runtime_error, "Bad format");*/
    formatFASCN200 = std::make_shared<FASCN200BitFormat>();
    formatFASCN200->setLinearData(result);
    ASSERT_EQ(formatFASCN200->getAgencyCode(), 32);
    ASSERT_EQ(formatFASCN200->getSystemCode(), 1);
    ASSERT_EQ(formatFASCN200->getUid(), 92446);
    ASSERT_EQ(formatFASCN200->getSerieCode(), 0);
    ASSERT_EQ(formatFASCN200->getCredentialCode(), 1);
    ASSERT_EQ(formatFASCN200->getPersonIdentifier(), 1112223333);
    ASSERT_EQ(formatFASCN200->getOrganizationalCategory(), OC_FEDERAL_GOVERNMENT_AGENCY);
    ASSERT_EQ(formatFASCN200->getOrganizationalIdentifier(), 1223);
    ASSERT_EQ(formatFASCN200->getPOACategory(), POA_CIVIL);
}

TEST(test_format_utils, test_format_CustomFormat)
{
    auto formatCustom = std::make_shared<CustomFormat>();
    std::vector<std::shared_ptr<DataField>> fieldList;

    auto numberDataField = std::make_shared<NumberDataField>();
    numberDataField->setPosition(0);
    numberDataField->setDataLength(64);
    numberDataField->setValue(984654321);
    fieldList.push_back(numberDataField);

    auto binaryDataField = std::make_shared<BinaryDataField>();
    binaryDataField->setPosition(64);
    binaryDataField->setDataLength(160);
    binaryDataField->setPaddingChar(0xFF);
    binaryDataField->setValue({0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef, 0x12, 0x34,
                               0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef});
    fieldList.push_back(binaryDataField);

    auto stringDataField = std::make_shared<StringDataField>();
    stringDataField->setPosition(224);
    stringDataField->setPaddingChar('H');
    stringDataField->setDataLength(200);
    stringDataField->setValue("Le lamasticot sur kappou !");
    fieldList.push_back(stringDataField);

    auto parityDataField = std::make_shared<ParityDataField>();
    parityDataField->setPosition(424);
    parityDataField->setBitsUsePositions({0x01, 0x08, 0x0a, 0x0c, 0x12});
    parityDataField->setParityType(PT_ODD);
    fieldList.push_back(parityDataField);

    std::shared_ptr<DataRepresentation> littleEdian =
        std::make_shared<LittleEndianDataRepresentation>();

    auto numberLittleDataField = std::make_shared<NumberDataField>();
    numberLittleDataField->setDataRepresentation(littleEdian);
    numberLittleDataField->setPosition(425);
    numberLittleDataField->setDataLength(64);
    numberLittleDataField->setValue(984654321);
    fieldList.push_back(numberLittleDataField);

    auto binaryLittleDataField = std::make_shared<BinaryDataField>();
    binaryLittleDataField->setDataRepresentation(littleEdian);
    binaryLittleDataField->setPosition(489);
    binaryLittleDataField->setDataLength(160);
    binaryLittleDataField->setPaddingChar(0xFF);
    binaryLittleDataField->setValue({0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef, 0x12,
                                     0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef});
    fieldList.push_back(binaryLittleDataField);

    auto stringLittleDataField = std::make_shared<StringDataField>();
    stringLittleDataField->setDataRepresentation(littleEdian);
    stringLittleDataField->setPosition(649);
    stringLittleDataField->setPaddingChar('H');
    stringLittleDataField->setDataLength(200);
    stringLittleDataField->setValue("Le lamasticot sur kappou !");
    fieldList.push_back(stringLittleDataField);

    auto parityLittleDataField = std::make_shared<ParityDataField>();
    parityLittleDataField->setPosition(850);
    parityLittleDataField->setBitsUsePositions({501, 356, 286, 1, 623});
    parityLittleDataField->setParityType(PT_ODD);
    fieldList.push_back(parityLittleDataField);

    std::shared_ptr<DataRepresentation> nodatarepre =
        std::make_shared<NoDataRepresentation>();

    auto numberNoDataField = std::make_shared<NumberDataField>();
    numberNoDataField->setDataRepresentation(nodatarepre);
    numberNoDataField->setPosition(851);
    numberNoDataField->setDataLength(64);
    numberNoDataField->setValue(984654321);
    fieldList.push_back(numberNoDataField);

    auto binaryNoDataField = std::make_shared<BinaryDataField>();
    binaryNoDataField->setDataRepresentation(nodatarepre);
    binaryNoDataField->setPosition(915);
    binaryNoDataField->setDataLength(160);
    binaryNoDataField->setPaddingChar(0xFF);
    binaryNoDataField->setValue({0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef, 0x12,
                                 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef});
    fieldList.push_back(binaryNoDataField);

    auto stringNoDataField = std::make_shared<StringDataField>();
    stringNoDataField->setDataRepresentation(nodatarepre);
    stringNoDataField->setPosition(1075);
    stringNoDataField->setPaddingChar('H');
    stringNoDataField->setDataLength(200);
    stringNoDataField->setValue("Le lamasticot sur kappou !");
    fieldList.push_back(stringNoDataField);

    auto parityNoDataField = std::make_shared<ParityDataField>();
    parityNoDataField->setPosition(1275);
    parityNoDataField->setBitsUsePositions({598, 123, 452, 21, 900});
    parityNoDataField->setParityType(PT_ODD);
    fieldList.push_back(parityNoDataField);

    formatCustom->setFieldList(fieldList);
    auto formatBuf = formatCustom->getLinearData();
    auto result    = ByteVector(
        {0x00, 0x00, 0x00, 0x00, 0x3a, 0xb0, 0xa1, 0xf1, 0x12, 0x34, 0x56, 0x78, 0x9a,
         0xbc, 0xcd, 0xef, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef, 0xff, 0xff,
         0xff, 0xff, 0x4c, 0x65, 0x20, 0x6c, 0x61, 0x6d, 0x61, 0x73, 0x74, 0x69, 0x63,
         0x6f, 0x74, 0x20, 0x73, 0x75, 0x72, 0x20, 0x6b, 0x61, 0x70, 0x70, 0x6f, 0x75,
         0x20, 0xf8, 0xd0, 0xd8, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xff, 0xff, 0xff,
         0xf7, 0xe6, 0xde, 0x4d, 0x3c, 0x2b, 0x1a, 0x09, 0x77, 0xe6, 0xde, 0x4d, 0x3c,
         0x2b, 0x1a, 0x09, 0x10, 0x3a, 0xb7, 0xb8, 0x38, 0x30, 0xb5, 0x90, 0x39, 0x3a,
         0xb9, 0x90, 0x3a, 0x37, 0xb1, 0xb4, 0xba, 0x39, 0xb0, 0xb6, 0xb0, 0xb6, 0x10,
         0x32, 0xa6, 0x3e, 0x34, 0x36, 0x07, 0x40, 0x00, 0x00, 0x00, 0x02, 0x46, 0x8a,
         0xcf, 0x13, 0x57, 0x99, 0xbd, 0xe2, 0x46, 0x8a, 0xcf, 0x13, 0x57, 0x99, 0xbd,
         0xff, 0xff, 0xff, 0xff, 0xe9, 0x8c, 0xa4, 0x0d, 0x8c, 0x2d, 0xac, 0x2e, 0x6e,
         0x8d, 0x2c, 0x6d, 0xee, 0x84, 0x0e, 0x6e, 0xae, 0x44, 0x0d, 0x6c, 0x2e, 0x0e,
         0x0d, 0xee, 0xa4, 0x10});
    ASSERT_EQ(formatBuf, result);
    formatCustom = std::make_shared<CustomFormat>();
    formatCustom->setFieldList(fieldList);
    formatCustom->setLinearData(result);

    auto numberFieldCheck =
        std::dynamic_pointer_cast<NumberDataField>(formatCustom->getFieldForPosition(0));
    ASSERT_EQ(numberFieldCheck->getValue(), 984654321);

    auto stringFieldCheck = std::dynamic_pointer_cast<StringDataField>(
        formatCustom->getFieldForPosition(224));
    ASSERT_EQ(stringFieldCheck->getValue(), "Le lamasticot sur kappou ");

    auto binaryFieldCheck = std::dynamic_pointer_cast<BinaryDataField>(
        formatCustom->getFieldForPosition(489));
    auto value = binaryFieldCheck->getValue();
    auto rvalue =
        ByteVector({0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef, 0x12, 0x34,
                    0x56, 0x78, 0x9a, 0xbc, 0xcd, 0xef, 0xff, 0xff, 0xff, 0xff});
    ASSERT_EQ(value, rvalue);
}

TEST(test_format_utils, test_binary_field)
{
    BinaryDataField bdf;
    BitsetStream unused;
    bdf.getLinearData(unused);
}

TEST(test_format_utils, test_binary_field_save_and_reload)
{
    for (const ByteVector &value :
         {ByteVector(), ByteVector{0x01}, ByteVector{0x01, 0x02, 0x00, 0xAB}})
    {
        BinaryDataField field;
        field.setValue(value);
        for (int i = 0; i < 2; ++i)
        {
            BinaryDataField reloaded;
            reloaded.XmlSerializable::unSerialize(field.XmlSerializable::serialize(), "");
            EXPECT_EQ(value, reloaded.getValue());
            field.setValue(reloaded.getValue());
        }
    }

    // Older versions wrote a space after the last byte.
    BinaryDataField field;
    boost::property_tree::ptree node;
    field.serialize(node);
    auto &fieldNode = node.get_child("BinaryDataField");
    fieldNode.put("Value", "01 02 ab ");
    field.unSerialize(fieldNode);
    EXPECT_EQ((ByteVector{0x01, 0x02, 0xAB}), field.getValue());
}

TEST(test_format_utils, test_format_CustomFormat_bcdnibble)
{
    std::shared_ptr<DataRepresentation> nodatarepre =
        std::make_shared<NoDataRepresentation>();
    auto formatCustom = std::make_shared<CustomFormat>();
    std::vector<std::shared_ptr<DataField>> fieldList;

    auto numberNoDataField2 = std::make_shared<NumberDataField>();
    numberNoDataField2->setDataRepresentation(nodatarepre);
    numberNoDataField2->setDataType(std::make_shared<BCDNibbleDataType>());
    numberNoDataField2->setDataLength(20);
    numberNoDataField2->setValue(12345);
    fieldList.push_back(numberNoDataField2);

    formatCustom->setFieldList(fieldList);
    auto formatBuf = formatCustom->getLinearData();
    auto expected  = ByteVector{0x01 << 4 | 0x02, 0x03 << 4 | 0x04, 0x05 << 4 | 0x00};
    ASSERT_EQ(expected, formatBuf);
}

TEST(test_format_utils, test_format_CustomFormat_bcdnibble_2)
{
    std::shared_ptr<DataRepresentation> nodatarepre =
        std::make_shared<NoDataRepresentation>();
    auto formatCustom = std::make_shared<CustomFormat>();
    std::vector<std::shared_ptr<DataField>> fieldList;

    auto numberNoDataField2 = std::make_shared<NumberDataField>();
    numberNoDataField2->setDataRepresentation(nodatarepre);
    numberNoDataField2->setDataType(std::make_shared<BCDNibbleDataType>());
    numberNoDataField2->setDataLength(24);
    numberNoDataField2->setValue(12345);
    fieldList.push_back(numberNoDataField2);

    formatCustom->setFieldList(fieldList);
    auto formatBuf = formatCustom->getLinearData();
    auto expected  = ByteVector{0x00 << 4 | 0x01, 0x02 << 4 | 0x03, 0x04 << 4 | 0x05};
    ASSERT_EQ(expected, formatBuf);
}

TEST(test_format_utils, test_format_CustomFormat_bcdnibble_3)
{
    std::shared_ptr<DataRepresentation> nodatarepre =
        std::make_shared<NoDataRepresentation>();
    auto formatCustom = std::make_shared<CustomFormat>();
    std::vector<std::shared_ptr<DataField>> fieldList;

    auto numberNoDataField2 = std::make_shared<NumberDataField>();
    numberNoDataField2->setDataRepresentation(nodatarepre);
    numberNoDataField2->setDataType(std::make_shared<BCDNibbleDataType>());
    numberNoDataField2->setDataLength(22);
    numberNoDataField2->setValue(12345);
    fieldList.push_back(numberNoDataField2);

    formatCustom->setFieldList(fieldList);
    auto formatBuf = formatCustom->getLinearData();
    auto expected  = ByteVector{0x01 << 4 | 0x02, 0x03 << 4 | 0x04, 0x05 << 4 | 0x00};
    ASSERT_EQ(expected, formatBuf);
}

TEST(test_format_utils, test_format_CustomFormat_bcdnibble_little_endian_bits)
{
    std::shared_ptr<DataRepresentation> nodatarepre =
        std::make_shared<NoDataRepresentation>();
    auto formatCustom = std::make_shared<CustomFormat>();
    auto dataType     = std::make_shared<BCDNibbleDataType>();
    dataType->setBitDataRepresentationType(ET_LITTLEENDIAN);
    std::vector<std::shared_ptr<DataField>> fieldList;

    auto numberNoDataField2 = std::make_shared<NumberDataField>();
    numberNoDataField2->setDataRepresentation(nodatarepre);
    numberNoDataField2->setDataType(dataType);
    numberNoDataField2->setDataLength(8);
    numberNoDataField2->setValue(32);
    fieldList.push_back(numberNoDataField2);

    formatCustom->setFieldList(fieldList);
    auto formatBuf = formatCustom->getLinearData();
    auto expected  = ByteVector{0b11000100};
    ASSERT_EQ(expected, formatBuf);
}

namespace
{
std::shared_ptr<BinaryDataField> binaryField(unsigned int position, const ByteVector &value)
{
    auto field = std::make_shared<BinaryDataField>();
    field->setPosition(position);
    field->setDataLength(static_cast<unsigned int>(value.size()) * 8);
    field->setValue(value);
    return field;
}

std::shared_ptr<ChecksumDataField> checksumField(unsigned int position, ChecksumType type,
                                                 std::vector<unsigned int> bits = {})
{
    auto field = std::make_shared<ChecksumDataField>(type);
    field->setName("Check");
    field->setPosition(position);
    field->setBitsUsePositions(bits);
    return field;
}

std::shared_ptr<ParityDataField> parityField(unsigned int position,
                                             std::vector<unsigned int> bits)
{
    auto field = std::make_shared<ParityDataField>();
    field->setPosition(position);
    field->setBitsUsePositions(bits);
    return field;
}

std::shared_ptr<CustomFormat> customFormat(std::vector<std::shared_ptr<DataField>> fields)
{
    auto format = std::make_shared<CustomFormat>();
    format->setFieldList(fields);
    return format;
}

std::vector<unsigned int> bitRange(unsigned int first, unsigned int end)
{
    std::vector<unsigned int> bits;
    for (; first < end; ++first)
        bits.push_back(first);
    return bits;
}

const ByteVector digits = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
}

TEST(test_format_utils, checksum_algorithms)
{
    // Usual check values of the algorithms: checksums of "123456789".
    const std::vector<std::pair<ChecksumType, std::string>> expected = {
        {CHECKSUM_XOR, "31"},
        {CHECKSUM_SUM, "dd"},
        {CHECKSUM_CRC8, "f4"},
        {CHECKSUM_CRC16, "bb3d"},
        {CHECKSUM_CRC_CCITT, "29b1"},
        {CHECKSUM_CRC_A, "bf05"},
        {CHECKSUM_CRC_B, "906e"},
        {CHECKSUM_CRC32, "cbf43926"},
        {CHECKSUM_MD5, "25f9e794323b453885f5181f1b624d0b"},
        {CHECKSUM_SHA1, "f7c3bc1d808e04732adf679965ccc34ca7ae3441"},
        {CHECKSUM_SHA256, "15e2b0d3c33891ebb0f1ef609ec419420c20e320ce94c65fbc8c3312448eb225"},
        {CHECKSUM_SHA512, "d9e6762dd1c8eaf6d61b3c6192fc408d4d6d5f1176d0c29169bc24e71c3f274ad27fcd5811b313d681f7e55ec02d73d499c95455b6b5bb503acf574fba8ffe85"}};

    for (const auto &e : expected)
    {
        SCOPED_TRACE(e.first);
        auto format = customFormat({binaryField(0, digits), checksumField(72, e.first)});
        EXPECT_EQ(72 + e.second.size() * 4, format->getDataLength());
        const ByteVector data = format->getLinearData();
        EXPECT_EQ(BufferHelper::fromHexString(e.second),
                  ByteVector(data.begin() + 9, data.end()));
        EXPECT_NO_THROW(format->setLinearData(data));
    }
    EXPECT_THROW(ChecksumDataField(static_cast<ChecksumType>(0x7F)), LibLogicalAccessException);
}

TEST(test_format_utils, checksum_little_endian)
{
    auto checksum = checksumField(72, CHECKSUM_CRC_A);
    checksum->setDataRepresentation(std::make_shared<LittleEndianDataRepresentation>());
    auto format           = customFormat({binaryField(0, digits), checksum});
    const ByteVector data = format->getLinearData();
    EXPECT_EQ((ByteVector{0x05, 0xBF}), ByteVector(data.begin() + 9, data.end()));
    EXPECT_NO_THROW(format->setLinearData(data));
}

TEST(test_format_utils, checksum_detects_every_changed_bit)
{
    auto format = customFormat({binaryField(0, digits), checksumField(72, CHECKSUM_CRC16)});
    const ByteVector data = format->getLinearData();
    for (unsigned int bit = 0; bit < data.size() * 8; ++bit)
    {
        ByteVector changed = data;
        changed[bit / 8] ^= 0x80 >> (bit % 8);
        EXPECT_THROW(format->setLinearData(changed), LibLogicalAccessException) << bit;
    }
    EXPECT_THROW(format->setLinearData(ByteVector(data.begin(), data.end() - 1)),
                 LibLogicalAccessException);
}

TEST(test_format_utils, checksum_of_chosen_bits)
{
    // Only the second byte, and not aligned on a byte in the format.
    auto format = customFormat({binaryField(0, {0x12, 0x34}), parityField(16, {0}),
                                checksumField(17, CHECKSUM_XOR, bitRange(8, 16))});
    // 0x12 0x34, parity 0, then 0x34
    EXPECT_EQ((ByteVector{0x12, 0x34, 0x1A, 0x00}), format->getLinearData());
    EXPECT_NO_THROW(format->setLinearData({0x12, 0x34, 0x1A, 0x00}));
    EXPECT_NO_THROW(format->setLinearData({0x14, 0x34, 0x1A, 0x00})); // not covered

    // 0 bits complete the last byte.
    format = customFormat(
        {binaryField(0, {0xFF, 0xFF}), checksumField(16, CHECKSUM_XOR, bitRange(0, 12))});
    EXPECT_EQ((ByteVector{0xFF, 0xFF, 0x0F}), format->getLinearData());

    // Bits outside of the format.
    format = customFormat(
        {binaryField(0, {0x12}), checksumField(8, CHECKSUM_XOR, bitRange(100, 108))});
    EXPECT_THROW(format->getLinearData(), LibLogicalAccessException);
}

TEST(test_format_utils, checksum_counts_its_own_bits_as_zero)
{
    auto format = customFormat({checksumField(0, CHECKSUM_SUM, bitRange(0, 24)),
                                binaryField(8, {0x12, 0x34})});
    EXPECT_EQ((ByteVector{0x46, 0x12, 0x34}), format->getLinearData());
    EXPECT_NO_THROW(format->setLinearData({0x46, 0x12, 0x34}));
}

TEST(test_format_utils, computed_fields_are_written_after_the_ones_they_cover)
{
    // The checksum, first, covers the last parity. The other parity depends on nothing else.
    std::vector<std::shared_ptr<DataField>> fields = {
        checksumField(0, CHECKSUM_XOR, bitRange(16, 24)), binaryField(8, {0x80}),
        parityField(16, {9}), parityField(23, {8})};
    for (int i = 0; i < 4; ++i)
    {
        auto format = customFormat(fields);
        EXPECT_EQ((ByteVector{0x01, 0x80, 0x01}), format->getLinearData());
        EXPECT_NO_THROW(format->setLinearData({0x01, 0x80, 0x01}));
        std::rotate(fields.begin(), fields.begin() + 1, fields.end());
    }

    // A checksum over a checksum.
    auto format = customFormat({checksumField(24, CHECKSUM_SUM), checksumField(16, CHECKSUM_XOR),
                                binaryField(0, {0x01, 0x03})});
    EXPECT_EQ((ByteVector{0x01, 0x03, 0x02, 0x06}), format->getLinearData());
}

TEST(test_format_utils, checksum_without_position)
{
    auto checksum = checksumField(UNKNOWN_FIELD_POSITION, CHECKSUM_XOR, bitRange(0, 16));
    auto format   = customFormat({binaryField(0, {0x01, 0x03}), checksum});
    EXPECT_EQ((ByteVector{0x01, 0x03, 0x02}), format->getLinearData());
    EXPECT_NO_THROW(format->setLinearData({0x01, 0x03, 0x02}));

    checksum->setBitsUsePositions({});
    EXPECT_THROW(format->getLinearData(), LibLogicalAccessException);
}

TEST(test_format_utils, computed_fields_save_and_reload)
{
    auto checksum = checksumField(17, CHECKSUM_CRC_B, {0, 5, 300});
    checksum->setDataRepresentation(std::make_shared<LittleEndianDataRepresentation>());
    auto format = customFormat({binaryField(0, {0x12, 0x34}), parityField(16, {1, 2, 300}),
                                checksum, checksumField(33, CHECKSUM_SHA256)});
    auto reloaded = std::make_shared<CustomFormat>();
    reloaded->XmlSerializable::unSerialize(format->XmlSerializable::serialize(), "");

    EXPECT_EQ(4u, reloaded->getFieldList().size());
    EXPECT_TRUE(format->checkSkeleton(reloaded));
    EXPECT_EQ(format->XmlSerializable::serialize(), reloaded->XmlSerializable::serialize());

    auto field = std::dynamic_pointer_cast<ChecksumDataField>(reloaded->getFieldForPosition(17));
    ASSERT_TRUE(field != nullptr);
    EXPECT_EQ("Check", field->getName());
    EXPECT_TRUE(checksum->checkSkeleton(field));
    field->setBitsUsePositions({0, 5});
    EXPECT_FALSE(checksum->checkSkeleton(field));
    field->setBitsUsePositions({0, 5, 300});
    field->setChecksumType(CHECKSUM_CRC_A);
    EXPECT_FALSE(checksum->checkSkeleton(field));
    EXPECT_FALSE(checksum->checkSkeleton(parityField(17, {0, 5, 300})));
}

TEST(test_format_utils, short_skeletons_are_refused)
{
    // Formats with a skeleton: it must not be read past its end.
    const std::vector<std::shared_ptr<Format>> formats = {
        std::make_shared<Wiegand26Format>(), std::make_shared<Wiegand34WithFacilityFormat>(),
        std::make_shared<Wiegand35Format>(), std::make_shared<Wiegand37WithFacilityFormat>(),
        std::make_shared<Wiegand37WithFacilityRightParity2Format>(),
        std::make_shared<ASCIIFormat>()};
    for (const auto &format : formats)
    {
        EXPECT_THROW(format->setSkeletonLinearData({}), LibLogicalAccessException);
        ByteVector skeleton;
        skeleton.resize((format->getSkeletonLinearData(skeleton) + 7) / 8);
        ASSERT_FALSE(skeleton.empty());
        format->getSkeletonLinearData(skeleton);
        EXPECT_NO_THROW(format->setSkeletonLinearData(skeleton));
    }
}

TEST(test_format_utils, fields_without_position_come_last)
{
    // Whatever their order, they must not overwrite the ones with a position.
    std::vector<std::shared_ptr<DataField>> fields = {
        binaryField(UNKNOWN_FIELD_POSITION, {0xAA}), binaryField(8, {0xBB}),
        binaryField(0, {0xCC})};
    for (int i = 0; i < 3; ++i)
    {
        auto format = customFormat(fields);
        EXPECT_EQ(24u, format->getDataLength());
        EXPECT_EQ((ByteVector{0xCC, 0xBB, 0xAA}), format->getLinearData());
        std::rotate(fields.begin(), fields.begin() + 1, fields.end());
    }
}

TEST(test_format_utils, numbers_of_every_length)
{
    const std::vector<std::shared_ptr<DataRepresentation>> representations = {
        std::make_shared<BigEndianDataRepresentation>(),
        std::make_shared<LittleEndianDataRepresentation>(),
        std::make_shared<NoDataRepresentation>()};
    for (auto representation : representations)
        for (unsigned int length = 1; length <= 64; ++length)
            for (unsigned int position : {0, 3, 8})
                for (unsigned long long value :
                     {0x5AULL, 0x0123456789ABCDEFULL, 0x8000000000000001ULL, ~0ULL})
                {
                    value &= ~0ULL >> (64 - length);
                    auto number = std::make_shared<NumberDataField>();
                    number->setDataRepresentation(representation);
                    number->setPosition(position);
                    number->setDataLength(length);
                    number->setValue(value);
                    // The next field must not change.
                    auto next   = binaryField(position + length, {0xA5});
                    auto format = customFormat({number, next});

                    const auto data = format->getLinearData();
                    number->setValue(0);
                    next->setValue({0x00});
                    format->setLinearData(data);
                    ASSERT_EQ(value, static_cast<unsigned long long>(number->getValue()))
                        << representation->getName() << " " << length << " " << position;
                    ASSERT_EQ(ByteVector{0xA5}, next->getValue());
                }
}

TEST(test_format_utils, little_endian_numbers_with_a_partial_byte)
{
    // 0x256 on 10 bits: 0x56, then the two highest bits.
    for (std::shared_ptr<DataRepresentation> representation :
         std::vector<std::shared_ptr<DataRepresentation>>{
             std::make_shared<LittleEndianDataRepresentation>(),
             std::make_shared<NoDataRepresentation>()})
    {
        auto number = std::make_shared<NumberDataField>();
        number->setDataRepresentation(representation);
        number->setPosition(0);
        number->setDataLength(10);
        number->setValue(0x256);
        EXPECT_EQ((ByteVector{0x56, 0x80}), customFormat({number})->getLinearData());
    }
}

TEST(test_format_utils, binary_and_text_of_every_length)
{
    const ByteVector value = {0x5A, 0xC3, 0x96, 0xF1};
    const std::vector<std::shared_ptr<DataRepresentation>> representations = {
        std::make_shared<BigEndianDataRepresentation>(),
        std::make_shared<LittleEndianDataRepresentation>(),
        std::make_shared<NoDataRepresentation>()};
    for (auto representation : representations)
        for (unsigned int length = 1; length <= 32; ++length)
        {
            BitsetStream expected;
            expected.concat(value, 0, length);

            auto binary = binaryField(0, value);
            binary->setDataLength(length);
            binary->setDataRepresentation(representation);
            auto text = std::make_shared<StringDataField>();
            text->setPosition(length);
            text->setDataLength(length);
            text->setDataRepresentation(representation);
            text->setRawValue(value);
            auto next   = binaryField(2 * length, {0xA5});
            auto format = customFormat({binary, text, next});

            const auto data = format->getLinearData();
            binary->setValue({});
            text->setRawValue({});
            next->setValue({});
            format->setLinearData(data);
            ASSERT_EQ(expected.getData(), binary->getValue())
                << representation->getName() << " " << length;
            ASSERT_EQ(expected.getData(), text->getRawValue())
                << representation->getName() << " " << length;
            ASSERT_EQ(ByteVector{0xA5}, next->getValue());
        }
}

TEST(test_format_utils, tlv_fields_come_after_the_positioned_ones)
{
    auto first  = std::make_shared<TLVDataField>(static_cast<unsigned char>(0x01));
    auto second = std::make_shared<TLVDataField>(static_cast<unsigned char>(0x02));
    first->setValue("AB");
    second->setValue("C");
    auto fixed  = binaryField(0, {0xCC});
    auto format = customFormat({first, fixed, second});

    const ByteVector expected = {0xCC, 0x01, 0x02, 'A', 'B', 0x02, 0x01, 'C'};
    ASSERT_EQ(expected, format->getLinearData());
    ASSERT_EQ(64u, format->getDataLength());

    first->setValue("xx");
    second->setValue("x");
    fixed->setValue({0x00});
    format->setLinearData(expected);
    EXPECT_EQ("AB", first->getValue());
    EXPECT_EQ("C", second->getValue());
    EXPECT_EQ(ByteVector{0xCC}, fixed->getValue());
}

TEST(test_format_utils, numbers_with_little_endian_bits)
{
    const std::vector<std::shared_ptr<DataRepresentation>> representations = {
        std::make_shared<BigEndianDataRepresentation>(),
        std::make_shared<LittleEndianDataRepresentation>(),
        std::make_shared<NoDataRepresentation>()};
    std::shared_ptr<DataType> type = std::make_shared<BinaryDataType>();
    type->setBitDataRepresentationType(ET_LITTLEENDIAN);

    for (auto representation : representations)
    {
        auto number = std::make_shared<NumberDataField>();
        number->setPosition(0);
        number->setDataType(type);
        number->setDataRepresentation(representation);
        for (unsigned int length = 1; length <= 64; ++length)
            for (unsigned long long value :
                 {1ULL, 0x5AULL, 0x0123456789ABCDEFULL, 0x8000000000000001ULL, ~0ULL})
            {
                value &= ~0ULL >> (64 - length);
                number->setDataLength(length);
                number->setValue(value);
                auto format     = customFormat({number});
                const auto data = format->getLinearData();
                number->setValue(0);
                format->setLinearData(data);
                ASSERT_EQ(value, static_cast<unsigned long long>(number->getValue()))
                    << representation->getName() << " " << length;
            }

        // The bits are reversed in each byte, the order of the bytes doesn't change.
        number->setDataLength(16);
        number->setValue(0x0102);
        EXPECT_EQ(representation->getType() == ET_BIGENDIAN ? (ByteVector{0x80, 0x40})
                                                            : (ByteVector{0x40, 0x80}),
                  customFormat({number})->getLinearData());
    }
}

TEST(test_format_utils, binary_type_with_parity)
{
    BinaryDataType type;
    type.setRightParityType(PT_ODD);
    BitsetStream data = type.convert(0x5A, 8);
    EXPECT_EQ(9u, data.getBitSize());
    EXPECT_EQ(0x5AULL, type.revert(data, 8));
}

TEST(test_format_utils, bcd_nibbles_of_every_length)
{
    const std::vector<std::shared_ptr<DataRepresentation>> representations = {
        std::make_shared<BigEndianDataRepresentation>(),
        std::make_shared<LittleEndianDataRepresentation>(),
        std::make_shared<NoDataRepresentation>()};
    for (auto representation : representations)
        for (auto bitOrder : {ET_BIGENDIAN, ET_LITTLEENDIAN})
        {
            std::shared_ptr<DataType> type = std::make_shared<BCDNibbleDataType>();
            type->setBitDataRepresentationType(bitOrder);
            auto number = std::make_shared<NumberDataField>();
            number->setDataType(type);
            number->setDataRepresentation(representation);
            unsigned long long value = 0;
            for (unsigned int digit = 1; digit <= 15; ++digit)
            {
                value = value * 10 + digit % 10;
                number->setPosition(3);
                number->setDataLength(4 * digit);
                number->setValue(value);
                auto next       = binaryField(3 + 4 * digit, {0xA5});
                auto format     = customFormat({number, next});
                const auto data = format->getLinearData();
                number->setValue(0);
                next->setValue({});
                format->setLinearData(data);
                ASSERT_EQ(value, static_cast<unsigned long long>(number->getValue()))
                    << representation->getName() << " " << bitOrder << " " << digit;
                ASSERT_EQ(ByteVector{0xA5}, next->getValue());
            }
        }
}

TEST(test_format_utils, bcd_nibbles_with_an_odd_number_of_digits)
{
    std::shared_ptr<DataType> type = std::make_shared<BCDNibbleDataType>();
    auto number                    = std::make_shared<NumberDataField>();
    number->setPosition(0);
    number->setDataType(type);
    number->setDataLength(20);
    number->setValue(12345);

    // Like the even lengths, the bytes are swapped: 5, 34, 12.
    std::shared_ptr<DataRepresentation> representation =
        std::make_shared<BigEndianDataRepresentation>();
    number->setDataRepresentation(representation);
    EXPECT_EQ((ByteVector{0x53, 0x41, 0x20}), customFormat({number})->getLinearData());

    representation = std::make_shared<LittleEndianDataRepresentation>();
    number->setDataRepresentation(representation);
    EXPECT_EQ((ByteVector{0x12, 0x34, 0x50}), customFormat({number})->getLinearData());
}

#include "gtest/gtest.h"
#include <cstddef>
#include <logicalaccess/services/nfctag/nfcdata.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/nfctag/textrecord.hpp>
#include <logicalaccess/services/nfctag/lockcontroltlv.hpp>
#include <logicalaccess/services/nfctag/memorycontroltlv.hpp>

TEST(test_nfc_data, test_ndef_to_tlv)
{
  std::vector<uint8_t> testVec = {0xD1, 0x01, 0x04, 0x01, 'T', 'e', 's', 't'};
  std::shared_ptr<logicalaccess::NdefMessage> ndefMes = std::make_shared<logicalaccess::NdefMessage>(testVec);
  std::vector<uint8_t> resVec = logicalaccess::NfcData::dataToTLV(ndefMes);
  std::vector<uint8_t> tmpVec(resVec.begin() + 2, resVec.end() - 1);

  ASSERT_EQ(0x03, resVec[0]);
  ASSERT_EQ(testVec.size(), resVec[1]);
  ASSERT_EQ(testVec, tmpVec);
}

TEST(test_nfc_data, test_tlv_to_ndef)
{
  std::vector<uint8_t> testTLV = {0x03, 0x08 ,0xD1, 0x01, 0x04, 0x01, 'T', 'e', 's', 't', 0xFE};
  std::vector<uint8_t> tmpVec(testTLV.begin() + 6, testTLV.end() - 1);
  std::shared_ptr<logicalaccess::NdefMessage> ndefMes;
  ndefMes = std::dynamic_pointer_cast<logicalaccess::NdefMessage>(logicalaccess::NfcData::tlvToData(testTLV)[0]);
  std::vector<uint8_t> record;

  ASSERT_TRUE(ndefMes != nullptr);
  record = ndefMes->getRecords()[0]->getPayload();
  ASSERT_EQ(tmpVec, record);
}

TEST(test_nfc_data, test_lockcontrol_to_tlv)
{
  std::shared_ptr<logicalaccess::LockControlTlv> lock = std::make_shared<logicalaccess::LockControlTlv>(0x60);
  std::vector<uint8_t> resVec = logicalaccess::NfcData::dataToTLV(lock);

  ASSERT_EQ(resVec.size(), 0x05);
  ASSERT_EQ(0xA0, resVec[2]);
  ASSERT_EQ(lock->getNumberOfDynamicLockBits(), resVec[3]);
  ASSERT_EQ(0x44, resVec[4]);
}

TEST(test_nfc_data, test_tlv_to_lockcontrol)
{
  std::vector<uint8_t> tlv = {0x01, 0x03, 0xA0, 0x10, 0x44};
  std::shared_ptr<logicalaccess::LockControlTlv> lock = std::dynamic_pointer_cast<logicalaccess::LockControlTlv>(logicalaccess::NfcData::tlvToData(tlv)[0]);
  unsigned char bpp = tlv[4] >> 4;
  unsigned char blplb = tlv[4] << 4;

  blplb = blplb >> 4;
  ASSERT_FALSE(lock == nullptr);
  ASSERT_EQ(tlv[2] - 64, lock->getAdditionalDataSize());
  ASSERT_EQ(tlv[3], lock->getNumberOfDynamicLockBits());
  ASSERT_EQ(bpp, lock->getBytesPerPage());
  ASSERT_EQ(blplb,lock->getBytesLockedPerLockBit());
}

TEST(test_nfc_data, test_memorycontrol_to_tlv)
{
  std::shared_ptr<logicalaccess::MemoryControlTlv> mem = std::make_shared<logicalaccess::MemoryControlTlv>(0x8E, 0x04);
  std::vector<uint8_t> resVec = logicalaccess::NfcData::dataToTLV(mem);

  ASSERT_EQ(resVec.size(), 0x05);
  ASSERT_EQ(3, resVec[1]);
  ASSERT_EQ(0x8E, resVec[2]);
  ASSERT_EQ(0x04, resVec[3]);
  ASSERT_EQ(0x04, resVec[4]);
}

TEST(test_nfc_data, test_tlv_to_memorycontrol)
{
  std::vector<uint8_t> tlv = {0x02, 0x03, 0x8E, 0x04, 0x04};
  std::shared_ptr<logicalaccess::MemoryControlTlv> mem = std::dynamic_pointer_cast<logicalaccess::MemoryControlTlv>(logicalaccess::NfcData::tlvToData(tlv)[0]);

  ASSERT_FALSE(mem == nullptr);
  ASSERT_EQ(tlv[2], mem->getByteAddr());
  ASSERT_EQ(tlv[3], mem->getSize());
  ASSERT_EQ(tlv[4] & 0x0F, mem->getBytesPerPage());
}

// NDEF specification: type, identifier, then payload.
TEST(test_nfc_data, test_ndef_record_with_an_id)
{
  using namespace logicalaccess;
  NdefRecord record;
  record.init(TNF::TNF_MIME_MEDIA, {'t'}, {'i'}, {'p'});
  const std::vector<uint8_t> encoded = record.encode(true, true);
  ASSERT_EQ((std::vector<uint8_t>{0xDA, 0x01, 0x01, 0x01, 't', 'i', 'p'}), encoded);
  ASSERT_EQ(encoded, NdefMessage(encoded).encode());
}

// The message of a formatted tag that is empty can be a record of 3 bytes.
TEST(test_nfc_data, test_empty_ndef_record)
{
  const std::vector<uint8_t> empty = {0xD0, 0x00, 0x00};
  ASSERT_EQ(1u, logicalaccess::NdefMessage(empty).getRecords().size());
  ASSERT_THROW(logicalaccess::NdefMessage({0xD0, 0x00}), std::exception);
}

// The value of an unknown TLV (here 04) looks like a message.
TEST(test_nfc_data, test_unknown_tlv_is_skipped_as_a_whole)
{
  const std::vector<uint8_t> tlv = {0x04, 0x02, 0x03, 0x00, 0x03, 0x03, 0xD0, 0x00, 0x00, 0xFE};
  const auto list = logicalaccess::NfcData::tlvToData(tlv);
  ASSERT_EQ(1u, list.size());
  const auto message = logicalaccess::NdefMessage::TLVToNdefMessage(tlv);
  ASSERT_NE(nullptr, message);
  ASSERT_EQ(1u, message->getRecords().size());
}

TEST(test_nfc_data, test_multiple_ndef_messages)
{
  std::vector<uint8_t> testVec = {0xD1, 0x01, 0x04, 0x01, 'T', 'e', 's', 't'};
  std::vector<uint8_t> memoryVec;
  std::vector<uint8_t> ndefVec;
  std::vector<std::shared_ptr<logicalaccess::NfcData>> v;
  std::shared_ptr<logicalaccess::NdefMessage> ndefMes = std::make_shared<logicalaccess::NdefMessage>(testVec);
  std::shared_ptr<logicalaccess::LockControlTlv> lock = std::make_shared<logicalaccess::LockControlTlv>(0x60);
  std::shared_ptr<logicalaccess::MemoryControlTlv> mem = std::make_shared<logicalaccess::MemoryControlTlv>(0xE8, 0x04);

  testVec = logicalaccess::NfcData::dataToTLV(lock);
  memoryVec = logicalaccess::NfcData::dataToTLV(mem);
  ndefVec = logicalaccess::NfcData::dataToTLV(ndefMes);
  testVec.insert(testVec.end(), memoryVec.begin(), memoryVec.end());
  testVec.insert(testVec.end(), ndefVec.begin(), ndefVec.end());
  v = logicalaccess::NfcData::tlvToData(testVec);

  ASSERT_FALSE(v.size() != 3 );
  ASSERT_EQ(0x01, v[0]->getType());
  ASSERT_EQ(0x02, v[1]->getType());
  ASSERT_EQ(0x03, v[2]->getType());
}

namespace
{
// A message of exactly this many bytes (a MIME record whose payload makes up the rest).
std::shared_ptr<logicalaccess::NdefMessage> messageOfSize(size_t size)
{
  for (size_t payload = size; payload > 0; --payload)
  {
    auto message = std::make_shared<logicalaccess::NdefMessage>();
    message->addMimeMediaRecord("a/b", std::vector<uint8_t>(payload, 0x5A));
    if (message->encode().size() == size)
    {
      return message;
    }
  }
  return nullptr;
}

// 03 <length> <message> FE, with the length written by the test, not by the library: one
// byte up to 254, FF and two bytes (big endian) from 255 on.
std::vector<uint8_t> expectedTlv(const std::vector<uint8_t> &message)
{
  std::vector<uint8_t> tlv = {0x03};
  if (message.size() < 255)
  {
    tlv.push_back(static_cast<uint8_t>(message.size()));
  }
  else
  {
    tlv.push_back(0xFF);
    tlv.push_back(static_cast<uint8_t>(message.size() / 256));
    tlv.push_back(static_cast<uint8_t>(message.size() % 256));
  }
  tlv.insert(tlv.end(), message.begin(), message.end());
  tlv.push_back(0xFE);
  return tlv;
}
}

class test_nfc_tlv_length : public ::testing::TestWithParam<size_t>
{
};

// 254 bytes is the longest message with a one byte length; 255 is the first one with the
// three byte form. The old code wrote `03 FF` for 255 bytes and `03 00` for 256.
TEST_P(test_nfc_tlv_length, test_ndef_to_tlv_length_field)
{
  auto message = messageOfSize(GetParam());
  ASSERT_NE(nullptr, message);
  const std::vector<uint8_t> encoded = message->encode();
  ASSERT_EQ(GetParam(), encoded.size());

  const std::vector<uint8_t> tlv = logicalaccess::NdefMessage::NdefMessageToTLV(message);

  ASSERT_EQ(expectedTlv(encoded), tlv);
  ASSERT_EQ(tlv, logicalaccess::NfcData::dataToTLV(message));
}

TEST_P(test_nfc_tlv_length, test_tlv_to_ndef_length_field)
{
  auto message = messageOfSize(GetParam());
  ASSERT_NE(nullptr, message);
  const std::vector<uint8_t> encoded = message->encode();
  // What another program (a phone) writes: the bytes are not made by the library.
  const std::vector<uint8_t> tlv = expectedTlv(encoded);

  const auto list = logicalaccess::NfcData::tlvToData(tlv);
  ASSERT_EQ(1u, list.size());
  ASSERT_EQ(0x03, list[0]->getType());
  ASSERT_EQ(encoded, std::dynamic_pointer_cast<logicalaccess::NdefMessage>(list[0])->encode());

  const auto single = logicalaccess::NdefMessage::TLVToNdefMessage(tlv);
  ASSERT_NE(nullptr, single);
  ASSERT_EQ(encoded, single->encode());
}

TEST_P(test_nfc_tlv_length, test_message_survives_write_and_read)
{
  auto message = messageOfSize(GetParam());
  ASSERT_NE(nullptr, message);
  const std::vector<uint8_t> encoded = message->encode();

  const std::vector<uint8_t> tlv = logicalaccess::NfcData::dataToTLV(message);
  const auto list = logicalaccess::NfcData::tlvToData(tlv);

  ASSERT_EQ(1u, list.size());
  ASSERT_EQ(encoded, std::dynamic_pointer_cast<logicalaccess::NdefMessage>(list[0])->encode());
}

INSTANTIATE_TEST_SUITE_P(Sizes, test_nfc_tlv_length,
                         ::testing::Values(100u, 254u, 255u, 256u, 300u, 489u, 1000u, 65534u));

TEST(test_nfc_data, test_ndef_to_tlv_refuses_a_message_that_no_tlv_can_hold)
{
  auto message = messageOfSize(65535);
  ASSERT_NE(nullptr, message);

  ASSERT_THROW(logicalaccess::NdefMessage::NdefMessageToTLV(message), std::exception);
}

// A three byte length that a one byte length could hold is not the shortest form, but it
// is valid and is read.
TEST(test_nfc_data, test_tlv_to_ndef_three_byte_length_of_a_short_message)
{
  std::vector<uint8_t> tlv = {0x03, 0xFF, 0x00, 0x08, 0xD1, 0x01, 0x04, 0x01, 'T', 'e', 's', 't', 0xFE};

  const auto list = logicalaccess::NfcData::tlvToData(tlv);

  ASSERT_EQ(1u, list.size());
  ASSERT_EQ(std::vector<uint8_t>({'T', 'e', 's', 't'}),
            std::dynamic_pointer_cast<logicalaccess::NdefMessage>(list[0])->getRecords()[0]->getPayload());
}

// A record with a payload of 256 bytes or more has no short record flag and a four byte
// payload length (big endian). The parser used to read the length as little endian and to
// step one byte too far, so no message with such a record could be read back.
namespace
{
std::vector<uint8_t> longRecord(size_t payload, bool withId, bool first, bool last)
{
  std::vector<uint8_t> record;
  // TNF 2 (MIME media), no short record flag, MB and ME as asked, IL when there is an id.
  record.push_back(static_cast<uint8_t>(0x02 | (first ? 0x80 : 0) | (last ? 0x40 : 0) | (withId ? 0x08 : 0)));
  record.push_back(0x03); // type length
  record.push_back(static_cast<uint8_t>(payload >> 24));
  record.push_back(static_cast<uint8_t>(payload >> 16));
  record.push_back(static_cast<uint8_t>(payload >> 8));
  record.push_back(static_cast<uint8_t>(payload));
  if (withId)
  {
    record.push_back(0x02); // id length
  }
  record.insert(record.end(), {'a', '/', 'b'});
  if (withId)
  {
    record.insert(record.end(), {'I', 'D'});
  }
  for (size_t i = 0; i < payload; ++i)
  {
    record.push_back(static_cast<uint8_t>(i * 7 + 13));
  }
  return record;
}
}

TEST(test_nfc_data, test_ndef_message_with_a_long_record)
{
  for (size_t payload : {256u, 257u, 300u, 1000u, 65536u})
  {
    const std::vector<uint8_t> bytes = longRecord(payload, false, true, true);

    logicalaccess::NdefMessage message(bytes);

    ASSERT_EQ(1u, message.getRecords().size());
    const auto record = message.getRecords()[0];
    ASSERT_EQ(std::vector<uint8_t>({'a', '/', 'b'}), record->getType());
    ASSERT_EQ(payload, record->getPayload().size());
    ASSERT_EQ(std::vector<uint8_t>(bytes.end() - static_cast<std::ptrdiff_t>(payload), bytes.end()),
              record->getPayload());
    ASSERT_EQ(bytes, message.encode());
  }
}

TEST(test_nfc_data, test_ndef_message_with_a_long_record_that_has_an_id)
{
  const std::vector<uint8_t> bytes = longRecord(300, true, true, true);

  logicalaccess::NdefMessage message(bytes);

  ASSERT_EQ(1u, message.getRecords().size());
  const auto record = message.getRecords()[0];
  ASSERT_EQ(std::vector<uint8_t>({'a', '/', 'b'}), record->getType());
  ASSERT_EQ(std::vector<uint8_t>({'I', 'D'}), record->getId());
  ASSERT_EQ(300u, record->getPayload().size());
  ASSERT_EQ(std::vector<uint8_t>(bytes.end() - 300, bytes.end()), record->getPayload());
  ASSERT_EQ(bytes, message.encode());
}

TEST(test_nfc_data, test_ndef_message_with_a_long_record_and_a_short_one)
{
  std::vector<uint8_t> bytes = longRecord(300, false, true, false);
  const std::vector<uint8_t> shortRecord = {0x51, 0x01, 0x04, 0x55, 0x04, 'a', '.', 'b'}; // ME, SR, URI
  bytes.insert(bytes.end(), shortRecord.begin(), shortRecord.end());

  logicalaccess::NdefMessage message(bytes);

  ASSERT_EQ(2u, message.getRecords().size());
  ASSERT_EQ(300u, message.getRecords()[0]->getPayload().size());
  ASSERT_EQ(std::vector<uint8_t>({0x04, 'a', '.', 'b'}), message.getRecords()[1]->getPayload());
}

// Bytes that end too early are an error, not a read behind the buffer.
TEST(test_nfc_data, test_ndef_message_with_a_cut_off_long_record)
{
  const std::vector<uint8_t> whole = longRecord(300, false, true, true);

  for (size_t cut : {5u, 6u, 7u, 9u, 100u})
  {
    const std::vector<uint8_t> bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(cut));
    ASSERT_THROW(logicalaccess::NdefMessage message(bytes), std::exception) << "cut at " << cut;
  }
  // The announced length is longer than what is there.
  ASSERT_THROW(logicalaccess::NdefMessage message(std::vector<uint8_t>(whole.begin(), whole.end() - 1)),
               std::exception);
}

// A TLV that is cut off is no message, and not an error.
TEST(test_nfc_data, test_tlv_to_ndef_truncated)
{
  const std::vector<std::vector<uint8_t>> truncated = {
      {0x03, 0xFF},                                // the length field is cut off
      {0x03, 0xFF, 0x01},                          // the length field is cut off
      {0x03, 0xFF, 0x01, 0xE9, 0xD1, 0x01, 0x01},  // the value is shorter than its length
      {0x03, 0x08, 0xD1, 0x01},                    // the same with the one byte length
  };
  for (const auto &tlv : truncated)
  {
    std::vector<std::shared_ptr<logicalaccess::NfcData>> list;
    ASSERT_NO_THROW(list = logicalaccess::NfcData::tlvToData(tlv));
    ASSERT_EQ(0u, list.size());
    ASSERT_EQ(nullptr, logicalaccess::NdefMessage::TLVToNdefMessage(tlv));
  }
}

// The old code stepped one byte too short over a proprietary TLV and read the last byte of
// its value (here FE, a terminator) as the next tag.
TEST(test_nfc_data, test_proprietary_tlv_is_skipped_as_a_whole)
{
  const std::vector<uint8_t> tlv = {0xFD, 0x02, 0x11, 0xFE, 0x03, 0x05, 0xD1, 0x01, 0x01, 0x54, 0x00, 0xFE};

  const auto list = logicalaccess::NfcData::tlvToData(tlv);
  ASSERT_EQ(1u, list.size());
  ASSERT_EQ(0x03, list[0]->getType());

  ASSERT_NE(nullptr, logicalaccess::NdefMessage::TLVToNdefMessage(tlv));
}

TEST(test_nfc_data, test_proprietary_tlv_with_a_three_byte_length_is_skipped_as_a_whole)
{
  std::vector<uint8_t> tlv = {0xFD, 0xFF, 0x01, 0x00};
  tlv.insert(tlv.end(), 256, 0xFE); // the value looks like terminators
  const std::vector<uint8_t> ndef = {0x03, 0x05, 0xD1, 0x01, 0x01, 0x54, 0x00, 0xFE};
  tlv.insert(tlv.end(), ndef.begin(), ndef.end());

  const auto list = logicalaccess::NfcData::tlvToData(tlv);
  ASSERT_EQ(1u, list.size());
  ASSERT_EQ(0x03, list[0]->getType());

  ASSERT_NE(nullptr, logicalaccess::NdefMessage::TLVToNdefMessage(tlv));
}

// Null TLVs are one byte long. TLVToNdefMessage() used to skip the byte behind each one.
TEST(test_nfc_data, test_null_tlvs_before_the_message)
{
  const std::vector<uint8_t> tlv = {0x00, 0x00, 0x03, 0x05, 0xD1, 0x01, 0x01, 0x54, 0x00, 0xFE};

  ASSERT_EQ(1u, logicalaccess::NfcData::tlvToData(tlv).size());
  ASSERT_NE(nullptr, logicalaccess::NdefMessage::TLVToNdefMessage(tlv));
}

TEST(test_nfc_data, test_lock_control_tlv_before_a_long_message)
{
  auto message = messageOfSize(300);
  ASSERT_NE(nullptr, message);
  std::vector<uint8_t> tlv = {0x01, 0x03, 0xA0, 0x10, 0x44};
  const std::vector<uint8_t> ndef = expectedTlv(message->encode());
  tlv.insert(tlv.end(), ndef.begin(), ndef.end());

  const auto list = logicalaccess::NfcData::tlvToData(tlv);
  ASSERT_EQ(2u, list.size());
  ASSERT_EQ(0x01, list[0]->getType());
  ASSERT_EQ(0x03, list[1]->getType());

  const auto single = logicalaccess::NdefMessage::TLVToNdefMessage(tlv);
  ASSERT_NE(nullptr, single);
  ASSERT_EQ(message->encode(), single->encode());
}

TEST(test_nfc_data, test_types_are_only_well_known_with_their_tnf)
{
    using namespace logicalaccess;
    // A type "T" which is not the one of the NFC Forum, with the payload of a text record.
    for (const unsigned char tnf : {0x01, 0x04})
    {
        NdefMessage message(ByteVector({static_cast<unsigned char>(0xD0 | tnf), 0x01, 0x04,
                                        'T', 0x02, 'e', 'n', 'A'}));
        ASSERT_EQ(1u, message.getRecords().size());
        EXPECT_EQ(tnf == 0x01, std::dynamic_pointer_cast<TextRecord>(
                                   message.getRecords()[0]) != nullptr);
    }
}

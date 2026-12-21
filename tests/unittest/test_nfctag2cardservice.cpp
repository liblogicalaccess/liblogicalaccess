#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/nfctag2cardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/nfctag/ndefrecord.hpp>

using namespace logicalaccess;

namespace
{

/**
 * A Type 2 tag in memory. It answers readPage() like a reader does: the PC/SC readers
 * return several pages for one read (bytesPerRead 16), others return one page.
 */
class FakeUltralightCommands : public MifareUltralightCommands
{
  public:
    FakeUltralightCommands(ByteVector memory, size_t bytesPerRead)
        : memory_(std::move(memory))
        , bytesPerRead_(bytesPerRead)
    {
    }

    ByteVector readPage(int page) override
    {
        const size_t start = static_cast<size_t>(page) * 4;
        if (page < 0 || start >= memory_.size())
        {
            throw std::runtime_error("page outside of the tag");
        }
        // Parentheses: windows.h defines a min macro.
        const size_t end = (std::min)(memory_.size(), start + bytesPerRead_);
        return ByteVector(memory_.begin() + start, memory_.begin() + end);
    }

    void writePage(int, const ByteVector &) override
    {
        throw std::logic_error("these tests only read");
    }

  private:
    ByteVector memory_;
    size_t bytesPerRead_;
};

/// A 135 page tag (NTAG215): the capability container E1 10 3E 00 and the given data
/// area from page 4.
ByteVector ntag215Memory(const ByteVector &capabilityContainer, const ByteVector &data)
{
    ByteVector memory(135 * 4, 0x00);
    std::copy(capabilityContainer.begin(), capabilityContainer.end(),
              memory.begin() + 3 * 4);
    std::copy(data.begin(), data.end(), memory.begin() + 4 * 4);
    return memory;
}

std::shared_ptr<NFCTag2CardService> makeService(const ByteVector &memory,
                                                size_t bytesPerRead)
{
    auto chip     = std::make_shared<MifareUltralightChip>();
    auto commands = std::make_shared<FakeUltralightCommands>(memory, bytesPerRead);
    commands->setChip(chip);
    chip->setCommands(commands);
    return std::make_shared<NFCTag2CardService>(chip);
}

/**
 * Runs the call on its own thread and ends the process when it does not return: an
 * endless loop cannot be stopped from outside, and a test that never ends helps nobody.
 */
template <typename F>
auto callWithTimeout(F function) -> decltype(function())
{
    using Result = decltype(function());
    auto task    = std::make_shared<std::packaged_task<Result()>>(std::move(function));
    auto future  = task->get_future();
    std::thread([task] { (*task)(); }).detach();
    if (future.wait_for(std::chrono::seconds(20)) != std::future_status::ready)
    {
        std::fprintf(stderr, "FAILED: the call did not return within 20 s (endless loop)\n");
        std::fflush(stderr);
        std::_Exit(3);
    }
    return future.get();
}

ByteVector bytes(const std::string &text)
{
    return ByteVector(text.begin(), text.end());
}

/// 03 <length> <records> FE
ByteVector ndefTlv(const ByteVector &message)
{
    ByteVector tlv = {0x03, static_cast<unsigned char>(message.size())};
    tlv.insert(tlv.end(), message.begin(), message.end());
    tlv.push_back(0xFE);
    return tlv;
}

/// A short text record (D1 01 <length> 54 02 'e' 'n' <text>) of an English text.
ByteVector textRecord(const std::string &text)
{
    ByteVector record = {0xD1, 0x01, static_cast<unsigned char>(3 + text.size()), 0x54,
                         0x02, 'e',  'n'};
    const ByteVector content = bytes(text);
    record.insert(record.end(), content.begin(), content.end());
    return record;
}

const ByteVector FACTORY_CC = {0xE1, 0x10, 0x3E, 0x00};

} // namespace

class NfcTag2ReadNdef : public ::testing::TestWithParam<size_t>
{
};

// Before the fix this call never returned: on any tag with a data area the loop
// stored -1 ("not in a reserved area") in an unsigned int and added it to the index.
TEST_P(NfcTag2ReadNdef, ReturnsTheMessageOfAnInitializedTag)
{
    const std::string text = "Prepared by RFiDGear (S3)";
    auto service =
        makeService(ntag215Memory(FACTORY_CC, ndefTlv(textRecord(text))), GetParam());

    auto message = callWithTimeout([&] { return service->readNDEF(); });

    ASSERT_NE(nullptr, message);
    ASSERT_EQ(1u, message->getRecords().size());
    const auto record = message->getRecords()[0];
    EXPECT_EQ(ByteVector{'T'}, record->getType());
    ByteVector expected = {0x02, 'e', 'n'};
    const ByteVector content = bytes(text);
    expected.insert(expected.end(), content.begin(), content.end());
    EXPECT_EQ(expected, record->getPayload());
}

// A text record carries 0x02 ("en" has two letters). That byte is not a Memory Control
// TLV, so no part of a longer message may be taken for a reserved area and be lost.
TEST_P(NfcTag2ReadNdef, ReadsALongTextCompletely)
{
    std::string text;
    while (text.size() < 200)
    {
        text += "0123456789 abcdefghij ";
    }
    text.resize(200);
    // A message longer than 254 bytes needs the three byte TLV length: stay below it.
    auto service =
        makeService(ntag215Memory(FACTORY_CC, ndefTlv(textRecord(text))), GetParam());

    auto message = callWithTimeout([&] { return service->readNDEF(); });

    ASSERT_NE(nullptr, message);
    ASSERT_EQ(1u, message->getRecords().size());
    ByteVector expected = {0x02, 'e', 'n'};
    const ByteVector content = bytes(text);
    expected.insert(expected.end(), content.begin(), content.end());
    EXPECT_EQ(expected, message->getRecords()[0]->getPayload());
}

// The memory control TLV names bytes inside the data area that belong to something
// else. They are skipped, not read as part of the message.
TEST_P(NfcTag2ReadNdef, SkipsAReservedAreaOfAMemoryControlTlv)
{
    // URI record "https://example.com" without the prefix: 04 "example.com"
    const ByteVector uriRecord = {0xD1, 0x01, 0x0C, 0x55, 0x04, 'e', 'x', 'a',
                                  'm',  'p',  'l',  'e',  '.',  'c', 'o', 'm'};
    const ByteVector stream    = ndefTlv(uriRecord);

    // Data area: the memory control TLV (5 bytes), then the NDEF TLV with four bytes
    // of something else in the middle. The reserved area is given in tag bytes: the
    // data area starts at byte 16, the junk at index 12 of the data area.
    ByteVector data = {0x02, 0x03, 16 + 12, 0x04, 0x00};
    data.insert(data.end(), stream.begin(), stream.begin() + 7);
    data.insert(data.end(), {0xAA, 0xBB, 0xCC, 0xDD});
    data.insert(data.end(), stream.begin() + 7, stream.end());
    auto service = makeService(ntag215Memory(FACTORY_CC, data), GetParam());

    auto message = callWithTimeout([&] { return service->readNDEF(); });

    ASSERT_NE(nullptr, message);
    ASSERT_EQ(1u, message->getRecords().size());
    EXPECT_EQ(ByteVector({0x04, 'e', 'x', 'a', 'm', 'p', 'l', 'e', '.', 'c', 'o', 'm'}),
              message->getRecords()[0]->getPayload());
}

// The factory content of an NTAG215: an empty message. The call must return (a message
// or nothing) and not hang.
TEST_P(NfcTag2ReadNdef, ReturnsOnTheFactoryContentOfAnNtag215)
{
    auto service = makeService(
        ntag215Memory(FACTORY_CC, {0x03, 0x04, 0xD8, 0x00, 0x00, 0x00, 0xFE}), GetParam());

    EXPECT_NO_THROW(callWithTimeout([&] { return service->readNDEF(); }));
}

// A tag that is not formatted for NDEF has no message, and is not an error.
TEST_P(NfcTag2ReadNdef, ReturnsNothingForATagWithoutACapabilityContainer)
{
    auto blank   = makeService(ntag215Memory({0x00, 0x00, 0x00, 0x00}, {}), GetParam());
    auto noData  = makeService(ntag215Memory({0xE1, 0x10, 0x00, 0x00}, {}), GetParam());
    auto noNdef  = makeService(ntag215Memory({0xE1, 0x10, 0x3E, 0x00}, {}), GetParam());

    EXPECT_EQ(nullptr, callWithTimeout([&] { return blank->readNDEF(); }));
    EXPECT_EQ(nullptr, callWithTimeout([&] { return noData->readNDEF(); }));
    EXPECT_EQ(nullptr, callWithTimeout([&] { return noNdef->readNDEF(); }));
}

// readNDEF() and readData() read the same bytes.
TEST_P(NfcTag2ReadNdef, FindsTheSameMessageAsReadData)
{
    auto service = makeService(
        ntag215Memory(FACTORY_CC, ndefTlv(textRecord("same message"))), GetParam());

    auto message = callWithTimeout([&] { return service->readNDEF(); });
    auto list    = callWithTimeout([&] { return service->readData(); });

    ASSERT_NE(nullptr, message);
    ASSERT_EQ(1u, list.size());
    EXPECT_EQ(NDEF_MESSAGE, list[0]->getType());
    EXPECT_EQ(message->getRecords()[0]->getPayload(),
              std::dynamic_pointer_cast<NdefMessage>(list[0])->getRecords()[0]->getPayload());
}

// One page per read, and four pages per read as PC/SC readers answer.
INSTANTIATE_TEST_SUITE_P(BytesPerRead, NfcTag2ReadNdef, ::testing::Values(4u, 16u));

/**
* \file nfctag1cardservice.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief NFC Tag Type 1 card service.
*/

#include <logicalaccess/plugins/cards/topaz/nfctag1cardservice.hpp>

#include <algorithm>
#include <set>

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
const size_t PAGE_SIZE       = 8;
const size_t CC              = 1 * PAGE_SIZE;
const size_t TLV_START       = CC + 4;
const size_t RESERVED_START  = 13 * PAGE_SIZE; // Reserved, lock and OTP pages
const size_t RESERVED_END    = 16 * PAGE_SIZE;
const unsigned char TLV_NDEF = 0x03;
const unsigned char TLV_END  = 0xFE;
const ByteVector EMPTY       = {TLV_NDEF, 0x00, TLV_END};

/// Remove the bytes a lock control or memory control TLV reserves.
void removeReserved(std::vector<size_t> &area, size_t from, bool lockControl,
                    const ByteVector &value)
{
    size_t size = value[1] != 0 ? value[1] : 256;
    if (lockControl)
        size = (size + 7) / 8; // In bits
    const size_t start =
        (value[0] >> 4) * (static_cast<size_t>(1) << (value[2] & 0x0F)) + (value[0] & 0x0F);
    area.erase(std::remove_if(area.begin() + static_cast<std::ptrdiff_t>(from), area.end(),
                              [&](size_t address) {
                                  return address >= start && address < start + size;
                              }),
               area.end());
}
}

NFCTag1CardService::Memory NFCTag1CardService::readMemory()
{
    const auto commands = getTopazChip()->getTopazCommands();
    EXCEPTION_ASSERT_WITH_LOG(commands, CardException,
                              "Topaz commands not implemented on this reader.");
    const size_t nbBlocks = getTopazChip()->getNbBlocks(true);

    Memory memory;
    memory.data.resize(nbBlocks * PAGE_SIZE, 0x00);
    const auto load = [&](size_t first, size_t last) {
        const ByteVector pages =
            commands->readPages(static_cast<int>(first), static_cast<int>(last));
        EXCEPTION_ASSERT_WITH_LOG(pages.size() == (last - first + 1) * PAGE_SIZE,
                                  CardException, "The card returned an incomplete page.");
        std::copy(pages.begin(), pages.end(),
                  memory.data.begin() + static_cast<std::ptrdiff_t>(first * PAGE_SIZE));
    };
    load(1, 12);

    const unsigned char *cc = &memory.data[CC];
    memory.blank            = std::all_of(cc, cc + 4, [](unsigned char b) { return b == 0; });
    memory.valid            = cc[0] == 0xE1 && (cc[1] >> 4) == 1 && (cc[3] >> 4) == 0;
    memory.writable         = (cc[3] & 0x0F) == 0;
    if (memory.valid)
    {
        const size_t size = (static_cast<size_t>(cc[2]) + 1) * PAGE_SIZE;
        memory.truncated  = size > memory.data.size();
        if (!memory.truncated)
            memory.data.resize(size);
        if (memory.data.size() > RESERVED_END)
            load(RESERVED_END / PAGE_SIZE, memory.data.size() / PAGE_SIZE - 1);
        findMessage(memory);
    }
    return memory;
}

void NFCTag1CardService::findMessage(Memory &memory)
{
    memory.area.clear();
    for (size_t i = TLV_START; i < memory.data.size(); ++i)
    {
        if (i < RESERVED_START || i >= RESERVED_END)
            memory.area.push_back(i);
    }

    size_t i = 0;
    for (; i < memory.area.size(); )
    {
        const auto at            = [&](size_t j) { return memory.data[memory.area.at(j)]; };
        const unsigned char type = at(i);
        if (type == TLV_NDEF || type == TLV_END)
            break;
        if (type == 0x00)
        {
            ++i;
            continue;
        }
        if (i + 2 > memory.area.size())
            break;
        size_t start  = i + 2;
        size_t length = at(i + 1);
        if (length == 0xFF && i + 4 <= memory.area.size())
        {
            start  = i + 4;
            length = (at(i + 2) << 8) | at(i + 3);
        }
        EXCEPTION_ASSERT_WITH_LOG(start + length <= memory.area.size(), CardException,
                                  "The data of the tag are invalid.");
        if ((type == 0x01 || type == 0x02) && length == 3)
            removeReserved(memory.area, start + 3, type == 0x01,
                           {at(start), at(start + 1), at(start + 2)});
        i = start + length;
    }
    // A tag without any TLV yet: the message goes to the beginning.
    if (i == memory.area.size() &&
        std::all_of(memory.area.begin(), memory.area.end(),
                    [&](size_t address) { return memory.data[address] == 0x00; }))
        i = 0;
    memory.area.erase(memory.area.begin(),
                      memory.area.begin() + static_cast<std::ptrdiff_t>(i));
}

void NFCTag1CardService::format(Memory &memory)
{
    const bool isTopaz512 = memory.data.size() == 64 * PAGE_SIZE;
    if (!isTopaz512)
        memory.data.resize(15 * PAGE_SIZE);
    ByteVector header = {0xE1, 0x10,
                         static_cast<unsigned char>(memory.data.size() / PAGE_SIZE - 1), 0x00};
    if (isTopaz512)
    {
        // Lock control TLV (48 bits at 122) and memory control TLV (2 bytes at 120)
        header.insert(header.end(),
                      {0x01, 0x03, 0xF2, 0x30, 0x33, 0x02, 0x03, 0xF0, 0x02, 0x03});
    }
    header.insert(header.end(), EMPTY.begin(), EMPTY.end());
    std::copy(header.begin(), header.end(),
              memory.data.begin() + static_cast<std::ptrdiff_t>(CC));
    memory.valid = memory.writable = true;
    memory.truncated               = false;
    findMessage(memory);
}

void NFCTag1CardService::writeMessage(Memory &memory, ByteVector tlv, bool writeHeader)
{
    EXCEPTION_ASSERT_WITH_LOG(memory.writable, LibLogicalAccessException,
                              "The capability container of the tag does not allow writing.");
    if (tlv.size() == memory.area.size() + 1)
        tlv.pop_back(); // The terminator is optional at the end of the memory.
    EXCEPTION_ASSERT_WITH_LOG(tlv.size() <= memory.area.size() && tlv.size() >= 2,
                              LibLogicalAccessException,
                              "The NDEF message does not fit into the tag.");

    std::set<size_t> pages;
    for (size_t i = 0; i < tlv.size(); ++i)
    {
        memory.data[memory.area[i]] = tlv[i];
        pages.insert(memory.area[i] / PAGE_SIZE);
    }

    const auto commands = getTopazChip()->getTopazCommands();
    const auto write    = [&](size_t page) {
        const auto begin =
            memory.data.begin() + static_cast<std::ptrdiff_t>(page * PAGE_SIZE);
        commands->writePage(static_cast<int>(page), ByteVector(begin, begin + PAGE_SIZE));
    };

    // The length is written last: the message is empty if the card is removed too early.
    const size_t length     = memory.area[1];
    const size_t lengthPage = length / PAGE_SIZE;
    memory.data[length]     = 0x00;
    if (writeHeader)
    {
        for (size_t page = CC / PAGE_SIZE; page < lengthPage; ++page)
            pages.insert(page);
    }
    write(lengthPage);
    for (const size_t page : pages)
    {
        if (page != lengthPage)
            write(page);
    }
    if (tlv[1] != 0x00)
    {
        memory.data[length] = tlv[1];
        write(lengthPage);
    }
}

void NFCTag1CardService::writeNDEF(std::shared_ptr<NdefMessage> records)
{
    EXCEPTION_ASSERT_WITH_LOG(records, std::invalid_argument, "records cannot be null.");

    Memory memory     = readMemory();
    const bool isBlank = memory.blank;
    if (isBlank)
        format(memory);
    EXCEPTION_ASSERT_WITH_LOG(memory.valid, LibLogicalAccessException,
                              "The card holds data that is not NDEF. It is not overwritten.");
    writeMessage(memory, NdefMessage::NdefMessageToTLV(records), isBlank);
}

std::shared_ptr<NdefMessage> NFCTag1CardService::readNDEF()
{
    const Memory memory = readMemory();
    if (!memory.valid)
        return nullptr;

    ByteVector tlv;
    for (const size_t address : memory.area)
        tlv.push_back(memory.data[address]);
    const auto message = NdefMessage::TLVToNdefMessage(tlv);
    EXCEPTION_ASSERT_WITH_LOG(message || !memory.truncated, CardException,
                              "The reader can't read the whole memory of this card.");
    return message;
}

void NFCTag1CardService::eraseNDEF()
{
    Memory memory = readMemory();
    if (memory.valid)
        writeMessage(memory, EMPTY, false);
}
}

/**
 * \file nfctag5cardservice.cpp
 * \brief NFC Forum Type 5 Tag card service.
 */

#include <logicalaccess/plugins/cards/iso15693/nfctag5cardservice.hpp>

#include <algorithm>

#include <logicalaccess/plugins/cards/iso15693/iso15693location.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>

namespace logicalaccess
{
namespace
{
const unsigned char MAGIC_NUMBER          = 0xE1;
const unsigned char MAGIC_NUMBER_EXTENDED = 0xE2; // Block numbers of 2 bytes
const ByteVector EMPTY_MESSAGE            = {0x03, 0x00, 0xFE};

/**
 * \brief Get if the TLVs contain an entire NDEF message, or end without any.
 */
bool isComplete(const ByteVector &area)
{
    size_t i = 0;
    while (i < area.size())
    {
        if (area[i] == 0xFE)
            return true;
        if (area[i] == 0x00)
        {
            ++i;
            continue;
        }
        if (i + 1 >= area.size())
            return false;
        size_t header = 2;
        size_t length = area[i + 1];
        if (length == 0xFF)
        {
            if (i + 3 >= area.size())
                return false;
            header = 4;
            length = static_cast<size_t>((area[i + 2] << 8) | area[i + 3]);
        }
        if (area[i] == 0x03 && i + header + length <= area.size())
            return true;
        i += header + length;
    }
    return false;
}

ByteVector slice(const ByteVector &data, size_t begin, size_t end)
{
    return ByteVector(data.begin() + static_cast<std::ptrdiff_t>(begin),
                      data.begin() + static_cast<std::ptrdiff_t>(end));
}
}

NFCTag5CardService::NFCTag5CardService(std::shared_ptr<Chip> chip)
    : NFCTagCardService(chip)
    , storage_(chip)
{
}

std::shared_ptr<ISO15693Commands> NFCTag5CardService::getCommands() const
{
    const auto chip     = std::dynamic_pointer_cast<ISO15693Chip>(getChip());
    const auto commands = chip ? chip->getISO15693Commands() : nullptr;
    EXCEPTION_ASSERT_WITH_LOG(commands, CardException,
                              "ISO 15693 commands not implemented on this reader.");
    return commands;
}

ByteVector NFCTag5CardService::read(size_t block, size_t length)
{
    auto location   = std::make_shared<ISO15693Location>();
    location->block = static_cast<int>(block);
    return storage_.readData(location, nullptr, length, CB_DEFAULT);
}

void NFCTag5CardService::write(size_t block, const ByteVector &data)
{
    auto location   = std::make_shared<ISO15693Location>();
    location->block = static_cast<int>(block);
    storage_.writeData(location, nullptr, nullptr, data, CB_DEFAULT);
}

NFCTag5CardService::CapabilityContainer NFCTag5CardService::readCapabilityContainer()
{
    const ByteVector data = read(0, 8);
    CapabilityContainer cc;
    cc.blank = std::all_of(data.begin(), data.begin() + 4,
                           [](unsigned char byte) { return byte == 0x00; });
    // Version 1 of the mapping, and free read access
    cc.valid = (data[0] == MAGIC_NUMBER || data[0] == MAGIC_NUMBER_EXTENDED) &&
               (data[1] & 0xC0) == 0x40 && (data[1] & 0x0C) == 0x00;
    if (!cc.valid)
        return cc;

    cc.writable = (data[1] & 0x03) == 0x00;
    cc.size     = data[2] != 0 ? 4 : 8;
    cc.areaSize =
        8 * (data[2] != 0 ? data[2] : static_cast<size_t>((data[6] << 8) | data[7]));

    // Some cards give their whole size, for old Android versions.
    const auto info = getCommands()->getSystemInformation();
    if (info.hasVICCMemorySize)
    {
        const size_t size = static_cast<size_t>(info.nbBlocks * info.blockSize);
        const size_t left = size - (std::min)(size, cc.size);
        cc.areaSize       = (std::min)(cc.areaSize, left / 8 * 8);
    }
    return cc;
}

void NFCTag5CardService::writeCapabilityContainer()
{
    const auto info = getCommands()->getSystemInformation();
    EXCEPTION_ASSERT_WITH_LOG(info.hasVICCMemorySize, CardException,
                              "The memory size of the card is unknown.");
    const int size = (std::min)((info.nbBlocks * info.blockSize - 4) / 8, 0xFF);
    EXCEPTION_ASSERT_WITH_LOG(size > 0, CardException, "The card is too small.");

    // The phones must use the option flag to write on Tag-it: "special frame".
    const bool specialFrame = getChip()->getCardType() == "TagIt";
    write(0, {MAGIC_NUMBER, 0x40, static_cast<unsigned char>(size),
              static_cast<unsigned char>(specialFrame ? 0x10 : 0x00)});
}

std::shared_ptr<NdefMessage> NFCTag5CardService::readNDEF()
{
    const CapabilityContainer cc = readCapabilityContainer();
    if (!cc.valid)
        return nullptr;

    const size_t blockSize = storage_.getBlockSize(0);
    size_t block           = cc.size / blockSize;
    ByteVector area        = read(block++, blockSize);
    area                   = slice(area, cc.size % blockSize, area.size());
    while (area.size() < cc.areaSize && !isComplete(area))
    {
        const ByteVector data = read(block++, blockSize);
        area.insert(area.end(), data.begin(), data.end());
    }
    return NdefMessage::TLVToNdefMessage(area);
}

void NFCTag5CardService::writeArea(const CapabilityContainer &cc, const ByteVector &tlv)
{
    EXCEPTION_ASSERT_WITH_LOG(cc.writable, LibLogicalAccessException,
                              "The capability container of the tag does not allow writing.");
    EXCEPTION_ASSERT_WITH_LOG(tlv.size() <= cc.areaSize, LibLogicalAccessException,
                              "The NDEF message does not fit into the tag.");

    const size_t blockSize = storage_.getBlockSize(0);
    const size_t first     = cc.size / blockSize;
    const size_t used      = cc.size % blockSize;
    EXCEPTION_ASSERT_WITH_LOG(used + EMPTY_MESSAGE.size() <= blockSize, CardException,
                              "The blocks of the card are too small.");

    // The container can share its last block with the message.
    ByteVector data = used != 0 ? read(first, used) : ByteVector();
    ByteVector empty = data;
    data.insert(data.end(), tlv.begin(), tlv.end());
    if (data.size() <= blockSize)
    {
        write(first, data);
        return;
    }

    // The length of the message is written last: the tag is empty if the card is removed
    // too early.
    empty.insert(empty.end(), EMPTY_MESSAGE.begin(), EMPTY_MESSAGE.end());
    empty.resize(blockSize, 0x00);
    write(first, empty);
    write(first + 1, slice(data, blockSize, data.size()));
    write(first, slice(data, 0, blockSize));
}

void NFCTag5CardService::writeNDEF(std::shared_ptr<NdefMessage> records)
{
    EXCEPTION_ASSERT_WITH_LOG(records, std::invalid_argument, "records cannot be null.");

    CapabilityContainer cc = readCapabilityContainer();
    if (cc.blank)
    {
        writeCapabilityContainer();
        cc = readCapabilityContainer();
    }
    EXCEPTION_ASSERT_WITH_LOG(cc.valid, LibLogicalAccessException,
                              "The card holds data that is not NDEF. It is not overwritten.");
    writeArea(cc, NdefMessage::NdefMessageToTLV(records));
}

void NFCTag5CardService::eraseNDEF()
{
    const CapabilityContainer cc = readCapabilityContainer();
    if (cc.valid)
        writeArea(cc, EMPTY_MESSAGE);
}
}

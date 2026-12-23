/**
* \file nfctag3cardservice.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief NFC Tag Type 3 card service.
*/

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/felica/nfctag3cardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>
#include <logicalaccess/myexception.hpp>

#include <numeric>

namespace logicalaccess
{
namespace
{
// NFC Forum Type 3 Tag, Attribute Information block.
const size_t ATTR_NMAXB      = 3;
const size_t ATTR_WRITE_FLAG = 9;
const size_t ATTR_RW_FLAG    = 10;
const size_t ATTR_LENGTH     = 11;
const size_t ATTR_CHECKSUM   = 14;

const unsigned char WRITE_IN_PROGRESS = 0x0F;

unsigned short checksum(const ByteVector &attributes)
{
    return std::accumulate(attributes.begin(), attributes.begin() + ATTR_CHECKSUM,
                           static_cast<unsigned short>(0));
}

std::shared_ptr<FeliCaLocation> firstDataBlock(unsigned short code)
{
    auto location   = std::make_shared<FeliCaLocation>();
    location->code  = code;
    location->block = 1;
    return location;
}
}

ByteVector NFCTag3CardService::readAttributes()
{
    std::shared_ptr<FeliCaCommands> cmd = getFeliCaChip()->getFeliCaCommands();
    EXCEPTION_ASSERT_WITH_LOG(cmd, CardException,
                              "FeliCa commands not implemented on this reader.");
    ByteVector attributes = cmd->read(FELICA_CODE_NDEF_READ, 0);
    EXCEPTION_ASSERT(attributes.size() >= 16, CardException,
                     "Wrong Attribute Information block length.");
    attributes.resize(16);
    EXCEPTION_ASSERT(checksum(attributes) ==
                         ((attributes[ATTR_CHECKSUM] << 8) | attributes[ATTR_CHECKSUM + 1]),
                     CardException, "Wrong FeliCa Attribute Information CRC.");
    EXCEPTION_ASSERT((attributes[0] >> 4) == 1, CardException,
                     "The card isn't formatted for NDEF, or in an unknown version.");
    return attributes;
}

void NFCTag3CardService::writeAttributes(ByteVector attributes)
{
    const unsigned short sum      = checksum(attributes);
    attributes[ATTR_CHECKSUM]     = static_cast<unsigned char>(sum >> 8);
    attributes[ATTR_CHECKSUM + 1] = static_cast<unsigned char>(sum & 0xFF);
    getFeliCaChip()->getFeliCaCommands()->write(FELICA_CODE_NDEF_WRITE, 0, attributes);
}

void NFCTag3CardService::writeNDEF(std::shared_ptr<NdefMessage> records)
{
    const ByteVector data = records ? records->encode() : ByteVector();

    ByteVector attributes = readAttributes();
    EXCEPTION_ASSERT_WITH_LOG(attributes[ATTR_RW_FLAG] != 0x00, CardException,
                              "The NDEF data of this card is read-only.");
    const size_t capacity =
        16 * ((attributes[ATTR_NMAXB] << 8) | attributes[ATTR_NMAXB + 1]);
    EXCEPTION_ASSERT_WITH_LOG(data.size() <= capacity, CardException,
                              "The NDEF message is too long for this card.");

    if (!data.empty())
    {
        // If the card is removed now, readers will know the data isn't complete.
        attributes[ATTR_WRITE_FLAG] = WRITE_IN_PROGRESS;
        writeAttributes(attributes);
        std::dynamic_pointer_cast<StorageCardService>(
            getFeliCaChip()->getService(CST_STORAGE))
            ->writeData(firstDataBlock(FELICA_CODE_NDEF_WRITE), nullptr, nullptr, data,
                        CB_AUTOSWITCHAREA);
    }

    attributes[ATTR_WRITE_FLAG] = 0x00;
    attributes[ATTR_LENGTH]     = static_cast<unsigned char>((data.size() >> 16) & 0xFF);
    attributes[ATTR_LENGTH + 1] = static_cast<unsigned char>((data.size() >> 8) & 0xFF);
    attributes[ATTR_LENGTH + 2] = static_cast<unsigned char>(data.size() & 0xFF);
    writeAttributes(attributes);
}

std::shared_ptr<NdefMessage> NFCTag3CardService::readNDEF()
{
    const ByteVector attributes = readAttributes();
    EXCEPTION_ASSERT_WITH_LOG(attributes[ATTR_WRITE_FLAG] == 0x00, CardException,
                              "The last NDEF write was interrupted: the data isn't "
                              "complete.");

    const unsigned int length = (attributes[ATTR_LENGTH] << 16) |
                                (attributes[ATTR_LENGTH + 1] << 8) |
                                attributes[ATTR_LENGTH + 2];
    if (length == 0)
        return nullptr;

    return std::make_shared<NdefMessage>(
        std::dynamic_pointer_cast<StorageCardService>(
            getFeliCaChip()->getService(CST_STORAGE))
            ->readData(firstDataBlock(FELICA_CODE_NDEF_READ), nullptr, length,
                       CB_AUTOSWITCHAREA));
}

void NFCTag3CardService::eraseNDEF()
{
    writeNDEF(std::shared_ptr<NdefMessage>());
}
}
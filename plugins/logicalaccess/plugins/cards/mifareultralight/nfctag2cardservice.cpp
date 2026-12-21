/**
* \file nfctag2cardservice.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief NFC Tag Type 2 card service.
*/

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/nfctag2cardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
/// The first byte of a capability container that announces NDEF.
const unsigned char NDEF_MAGIC_NUMBER = 0xE1;

bool isNdefCapabilityContainer(const ByteVector &page3)
{
    // A PC/SC reader may return more than the four bytes of the page.
    return page3.size() >= 4 && page3[0] == NDEF_MAGIC_NUMBER;
}

bool isBlankPage(const ByteVector &page3)
{
    return page3.size() >= 4 && page3[0] == 0x00 && page3[1] == 0x00 &&
           page3[2] == 0x00 && page3[3] == 0x00;
}
} // namespace

void NFCTag2CardService::writeCapabilityContainer() const
{
    std::shared_ptr<MifareUltralightCommands> mfucmd(
        getMifareUltralightChip()->getMifareUltralightCommands());

    // Page 3 of these tags is one-time programmable: a write ORs the new bits into the
    // old ones and no bit can be cleared again. A capability container that is there is
    // valid and stays as it is; a write would only change it for the worse (the value
    // computed below is not the one of every chip: an NTAG215 has 0x3E, this gives
    // 0x3D, and 0x3E | 0x3D is 0x3F). Only a blank page is formatted.
    const ByteVector current = mfucmd->readPage(3);
    if (isNdefCapabilityContainer(current))
    {
        return;
    }
    if (!isBlankPage(current))
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Page 3 holds data that is not an NDEF capability "
                                 "container. It is not overwritten.");
    }

    unsigned short nbblocks = getMifareUltralightChip()->getNbBlocks();

    ByteVector CC;
    CC.push_back(0xE1); // NDEF present on tag
    CC.push_back(0x10); // Support version 1.0
    CC.push_back(static_cast<unsigned char>((nbblocks - 4) /
                                            2)); // Tag Type (= nb 8-bytes data blocks)
    CC.push_back(0x00);                          // No Lock
    mfucmd->writePage(3, CC);
}

void NFCTag2CardService::writeNDEF(std::shared_ptr<NdefMessage> records)
{
    std::shared_ptr<StorageCardService> storage =
        std::dynamic_pointer_cast<StorageCardService>(
            getMifareUltralightChip()->getService(CST_STORAGE));
    std::shared_ptr<MifareUltralightLocation> location(new MifareUltralightLocation());
    location->page = 4;
    const ByteVector tlv = NdefMessage::NdefMessageToTLV(records);

    // Format a blank tag, keep the capability container of a formatted one.
    writeCapabilityContainer();

    // What the capability container promises is checked before anything is written. A
    // message that is longer than the data area would run into the lock, configuration
    // and password pages behind it.
    const ByteVector cc =
        getMifareUltralightChip()->getMifareUltralightCommands()->readPage(3);
    if (!isNdefCapabilityContainer(cc))
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The tag is not formatted for NDEF.");
    }
    if ((cc[3] & 0x0F) != 0x00)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The capability container of the tag does not allow "
                                 "writing.");
    }
    if (tlv.size() > static_cast<size_t>(cc[2]) * 8)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The NDEF message does not fit into the data area of "
                                 "the tag.");
    }

    storage->writeData(location, std::shared_ptr<AccessInfo>(),
                       std::shared_ptr<AccessInfo>(), tlv, CB_AUTOSWITCHAREA);
}

void NFCTag2CardService::writeData(std::shared_ptr<NfcData> records, int addr)
{
    std::shared_ptr<StorageCardService> storage =
        std::dynamic_pointer_cast<StorageCardService>(
            getMifareUltralightChip()->getService(CST_STORAGE));
    ByteVector data = NfcData::dataToTLV(records);
    ByteVector tmp = {};
    unsigned int size = static_cast<unsigned int>(data.size());
    std::shared_ptr<MifareUltralightLocation> location(new MifareUltralightLocation());

    readData();
    addr += 16;
    location->page = addr / 4;
    location->byte_ = addr % 4;
    writeCapabilityContainer();
    for (unsigned int i = 0; i != size; i++)
    {
      int c = checkForReservedArea(i + addr);
      if (c != -1)
      {
        if (tmp.size() != 0)
        {
          location->page = addr / 4;
          location->byte_ = addr % 4;
          writeCapabilityContainer();
          storage->writeData(location, std::shared_ptr<AccessInfo>(),
                             std::shared_ptr<AccessInfo>(),
                             tmp, CB_AUTOSWITCHAREA);
        }
        addr += static_cast<int>(c + tmp.size() + 1);
        tmp.clear();
      }
      tmp.push_back(data[i]);
    }
    if (tmp.size() != 0)
    {
      location->page = addr / 4;
      location->byte_ = addr % 4;
      writeCapabilityContainer();
      storage->writeData(location, std::shared_ptr<AccessInfo>(),
                         std::shared_ptr<AccessInfo>(),
                         tmp, CB_AUTOSWITCHAREA);
    }
  }

std::shared_ptr<NdefMessage> NFCTag2CardService::readNDEF()
{
    std::shared_ptr<MifareUltralightCommands> mfucmd(
        getMifareUltralightChip()->getMifareUltralightCommands());
    std::vector<std::shared_ptr<NfcData>> dataList;
    ByteVector res;
    std::shared_ptr<NdefMessage> ret = nullptr;

    ByteVector CC = mfucmd->readPage(3);
    // Only take care if NDEF is present
    if (CC.size() >= 4 && CC[0] == 0xE1)
    {
        if (CC[2] > 0)
        {
            // Read all available data from data blocks
            ByteVector data = mfucmd->readPages(4, 4 + (CC[2] * 2) - 1);
            //ndef            = NdefMessage::TLVToNdefMessage(data);
            fillMemoryList(data);
            unsigned int size = static_cast<unsigned int>(data.size());
            unsigned int r;
            for (unsigned int i = 0; i != size; i++)
            {
              if ((r = checkForReservedArea(i)) != 0)
                i += r;
              else
                res.push_back(data[i]);
            }
            dataList = NfcData::tlvToData(res);
        }
    }
    for (unsigned int i = 0; i != dataList.size(); i++)
    {
      if (dataList[i]->getType() == NDEF_MESSAGE)
      {
        ret = std::dynamic_pointer_cast<NdefMessage>(dataList[i]);
        break ;
      }
    }
    return  ret;
}

std::vector<std::shared_ptr<NfcData>> NFCTag2CardService::readData()
{
    std::shared_ptr<MifareUltralightCommands> mfucmd(
        getMifareUltralightChip()->getMifareUltralightCommands());
    std::vector<std::shared_ptr<NfcData>> dataList;
    ByteVector res;

    ByteVector CC = mfucmd->readPage(3);
    // Only take care if NDEF is present
    if (CC.size() >= 4 && CC[0] == 0xE1)
    {
        if (CC[2] > 0)
        {
            // Read all available data from data blocks
            ByteVector data = mfucmd->readPages(4, 4 + (CC[2] * 2) - 1);
            fillMemoryList(data);
            unsigned int size = static_cast<unsigned int>(data.size());
            int r;
            for (unsigned int i = 0; i != size; i++)
            {
              if ((r = checkForReservedArea(i + 16)) != -1)
                i += r;
              else
                res.push_back(data[i]);
            }
            dataList = NfcData::tlvToData(res);
        }
    }
    return  dataList;
}

void NFCTag2CardService::eraseNDEF()
{
    std::shared_ptr<MifareUltralightCommands> mfucmd(
        getMifareUltralightChip()->getMifareUltralightCommands());

    // The capability container cannot be cleared on these tags (page 3 is one-time
    // programmable), and a tag without one is no longer an NDEF tag. The message is
    // erased by writing an empty NDEF message TLV at the start of the data area.
    if (!isNdefCapabilityContainer(mfucmd->readPage(3)))
    {
        return; // not formatted: there is no message
    }
    ByteVector emptyMessage = {0x03, 0x00, 0xFE, 0x00};
    mfucmd->writePage(4, emptyMessage);
}

int NFCTag2CardService::checkForReservedArea(unsigned int i)
{
  unsigned int res = -1;
  unsigned int size = static_cast<unsigned int>(_memoryList.size());

  for (unsigned int j = 0; j != size; j++)
  {
    if (static_cast<int>(i) >= _memoryList[j].byteAddr && static_cast<int>(i) < (_memoryList[j].byteAddr + _memoryList[j].size))
    {
      return _memoryList[j].byteAddr + _memoryList[j].size - i - 1;
    }
  }
  return res;
}

void NFCTag2CardService::fillMemoryList(ByteVector data)
{
  _memoryList.clear();
  size_t size =  data.size();
  for (size_t i = 0; i != size; i++)
  {
    if (data[i] == 0x02 && i + 5 < size)
    {
      MemoryData md;
      md.byteAddr = data[i + 2];
      md.size = data[i + 3];
      _memoryList.push_back(md);
      i+=4;
    }
  }
}
}

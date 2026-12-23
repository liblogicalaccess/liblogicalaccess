/**
 * \file mifareultralightchip.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight chip.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>
#include <logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightstoragecardservice.hpp>
#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/nfctag2cardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightuidchangercardservice.hpp>

namespace logicalaccess
{
MifareUltralightChip::MifareUltralightChip(std::string ct)
    : Chip(ct)
    , d_nbblocks(16)
{
}

MifareUltralightChip::MifareUltralightChip()
    : Chip(CHIP_MIFAREULTRALIGHT)
{
    d_nbblocks = 16;
}

MifareUltralightChip::~MifareUltralightChip()
{
}

unsigned short MifareUltralightChip::getNbBlocks(bool checkOnCard)
{
    if (checkOnCard)
    {
        try
        {
            std::shared_ptr<MifareUltralightCommands> mfucmd =
                getMifareUltralightCommands();
            d_nbblocks = 16; // Mifare Ultralight
            mfucmd->readPage(31);
            d_nbblocks = 32; // NTAG212 or Mifare Ultralight EV1 (MF0UL21)
            mfucmd->readPage(41);
            d_nbblocks = 42; // NTAG203F
            mfucmd->readPage(43);
            d_nbblocks = 44; // NTAG213
            mfucmd->readPage(47);
            d_nbblocks = 48; // Mifare Ultralight C
            mfucmd->readPage(125);
            d_nbblocks = 126; // NTAG215
            mfucmd->readPage(221);
            d_nbblocks = 222; // NTAG216
        }
        catch (std::exception &)
        {
        }
    }

    return d_nbblocks;
}

unsigned short MifareUltralightChip::getNbDataBlocks()
{
    const unsigned short nbblocks = getNbBlocks();
    switch (nbblocks)
    {
    case 42:                      // NTAG203
    case 44: return 36;           // NTAG213
    case 126: return 124;         // NTAG215, factory value
    case 222: return 218;         // NTAG216, factory value
    case 32: return 32;           // NTAG212 or Mifare Ultralight EV1 (MF0UL21)
    default: return nbblocks - 4;
    }
}

std::string MifareUltralightChip::getModelName()
{
    // The reader couldn't ask the card for its version: this is a guess from the size.
    switch (getNbBlocks())
    {
    case 32: return "NTAG212 or Mifare Ultralight EV1";
    case 42: return "NTAG203";
    case 44: return "NTAG213";
    case 126: return "NTAG215";
    case 222: return "NTAG216";
    default: return "Mifare Ultralight";
    }
}

ByteVector MifareUltralightChip::singleBit(int byte, int bit)
{
    ByteVector block(4, 0x00);
    block[byte] = static_cast<unsigned char>(1 << bit);
    return block;
}

ByteVector MifareUltralightChip::getLockBits(int page, int &lockBlock)
{
    // Setting a wrong lock bit can't be undone, so nothing is guessed.
    EXCEPTION_ASSERT_WITH_LOG(page >= 3 && page <= 15, std::invalid_argument,
                              "Page " + std::to_string(page) +
                                  " can't be locked on this card.");
    lockBlock = 2;
    return singleBit(2 + page / 8, page % 8);
}

bool MifareUltralightChip::canWriteBlock(int block) const
{
    return block > 2;
}

std::shared_ptr<LocationNode> MifareUltralightChip::getRootLocationNode()
{
    std::shared_ptr<LocationNode> rootNode;
    rootNode.reset(new LocationNode());

    const unsigned short nbblocks = getNbBlocks(true);
    rootNode->setName(getModelName());

    for (unsigned short i = 0; i < nbblocks; ++i)
    {
        addBlockNode(rootNode, i);
    }

    return rootNode;
}

void MifareUltralightChip::addBlockNode(std::shared_ptr<LocationNode> rootNode,
                                        int block) const
{
    char tmpName[255];
    std::shared_ptr<LocationNode> blockNode;
    blockNode.reset(new LocationNode());

    sprintf(tmpName, "Block %d", block);
    blockNode->setName(tmpName);
    blockNode->setLength(4);
    blockNode->setNeedAuthentication(true);
    blockNode->setCanWrite(canWriteBlock(block));

    std::shared_ptr<MifareUltralightLocation> location;
    location.reset(new MifareUltralightLocation());
    location->page  = block;
    location->byte_ = 0;

    blockNode->setLocation(location);
    blockNode->setParent(rootNode);
    rootNode->getChildrens().push_back(blockNode);
}

std::shared_ptr<CardService> MifareUltralightChip::getService(CardServiceType serviceType)
{
    std::shared_ptr<CardService> service;

    switch (serviceType)
    {
    case CST_ACCESS_CONTROL:
        service.reset(new AccessControlCardService(shared_from_this()));
        break;
    case CST_STORAGE:
        service.reset(new MifareUltralightStorageCardService(shared_from_this()));
        break;
    case CST_NFC_TAG: service.reset(new NFCTag2CardService(shared_from_this())); break;
    case CST_UID_CHANGER:
    {
        auto storage =
            std::make_shared<MifareUltralightStorageCardService>(shared_from_this());
        service.reset(new MifareUltralightUIDChangerCardService(storage));
        break;
    }
    default: break;
    }

    return service;
}

std::shared_ptr<AccessInfo> MifareUltralightChip::createAccessInfo() const
{
    std::shared_ptr<MifareUltralightAccessInfo> ret;
    ret.reset(new MifareUltralightAccessInfo());
    return ret;
}

std::shared_ptr<Location> MifareUltralightChip::createLocation() const
{
    std::shared_ptr<MifareUltralightLocation> ret;
    ret.reset(new MifareUltralightLocation());
    return ret;
}
}
/**
 * \file mifareultralightaeschip.cpp
 * \brief Mifare Ultralight AES chip.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaeschip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesstoragecardservice.hpp>

namespace logicalaccess
{
namespace
{
constexpr int LOCK_PAGE = 40; // Right behind the user memory.
}

MifareUltralightAESChip::MifareUltralightAESChip()
    : MifareUltralightChip(CHIP_MIFAREULTRALIGHTAES)
{
    d_nbblocks = 60;
}

bool MifareUltralightAESChip::hasVersion(const MifareUltralightVersion &version)
{
    return version.vendor == 0x04 && version.productType == 0x03 &&
           version.majorVersion == 0x04 && version.storageSize == 0x0F;
}

unsigned short MifareUltralightAESChip::getNbBlocks(bool /*checkOnCard*/)
{
    return d_nbblocks;
}

unsigned short MifareUltralightAESChip::getNbDataBlocks()
{
    return LOCK_PAGE - 4;
}

ByteVector MifareUltralightAESChip::getLockBits(int page, int &lockBlock)
{
    if (page < 16 || page >= LOCK_PAGE)
        return MifareUltralightChip::getLockBits(page, lockBlock);

    // Two pages for each bit.
    lockBlock     = LOCK_PAGE;
    const int bit = (page - 16) / 2;
    return singleBit(bit / 8, bit % 8);
}

std::string MifareUltralightAESChip::getModelName()
{
    return "Mifare Ultralight AES";
}

bool MifareUltralightAESChip::canWriteBlock(int block) const
{
    // Lock bytes, configuration and keys are behind the user memory.
    return MifareUltralightChip::canWriteBlock(block) && block < LOCK_PAGE;
}

std::shared_ptr<CardService>
MifareUltralightAESChip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_STORAGE)
        return std::make_shared<MifareUltralightAESStorageCardService>(shared_from_this());
    if (serviceType == CST_UID_CHANGER)
        return nullptr;
    return MifareUltralightChip::getService(serviceType);
}

std::shared_ptr<AccessInfo> MifareUltralightAESChip::createAccessInfo() const
{
    return std::make_shared<MifareUltralightAESAccessInfo>();
}
}

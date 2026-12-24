//
// Created by xaqq on 7/1/15.
//

#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL1Chip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl1storagecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl1accessinfo.hpp>

using namespace logicalaccess;


MifarePlusSL1Chip::MifarePlusSL1Chip(const std::string &cardType, int nb_sectors)
    : MifareChip(cardType, nb_sectors)
{
}

MifarePlusSL1_2kChip::MifarePlusSL1_2kChip()
    : MifarePlusSL1Chip("MifarePlus_SL1_2K", 32)
{
}

MifarePlusSL1_4kChip::MifarePlusSL1_4kChip()
    : MifarePlusSL1Chip("MifarePlus_SL1_4K", 40)
{
}

std::shared_ptr<CardService> MifarePlusSL1Chip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_STORAGE)
        return std::make_shared<MifarePlusSL1StorageCardService>(shared_from_this());

    // Everything else works as on a Mifare Classic.
    return MifareChip::getService(serviceType);
}

int MifarePlusSL1Chip::getSecurityLevel() const
{
    return 1;
}

std::shared_ptr<AccessInfo> MifarePlusSL1Chip::createAccessInfo() const
{
    std::shared_ptr<MifarePlusSL1AccessInfo> ret;
    ret.reset(new MifarePlusSL1AccessInfo());
    return ret;
}
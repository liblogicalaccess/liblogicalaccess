/**
 * \file mifareultralightev1chip.cpp
 * \brief Mifare Ultralight EV1 and NTAG21x chips.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1chip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1accessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1storagecardservice.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
struct MifareUltralightEV1Chip::Model
{
    unsigned char productType;
    unsigned char storageSize;
    const char *cardType;
    const char *name;
    unsigned short nbblocks;
    unsigned short nbUserBlocks; // From block 4.
    unsigned short nbDataBlocks; // What the factory announces for NDEF.
};

const MifareUltralightEV1Chip::Model *
MifareUltralightEV1Chip::findModel(const MifareUltralightVersion &version)
{
    static const Model models[] = {
        {0x03, 0x0B, CHIP_MIFAREULTRALIGHTEV1, "Mifare Ultralight EV1", 20, 12, 12},
        {0x03, 0x0E, CHIP_MIFAREULTRALIGHTEV1, "Mifare Ultralight EV1", 41, 32, 32},
        {0x04, 0x0B, CHIP_NTAG21X, "NTAG210", 20, 12, 12},
        {0x04, 0x0E, CHIP_NTAG21X, "NTAG212", 41, 32, 32},
        {0x04, 0x0F, CHIP_NTAG21X, "NTAG213", 45, 36, 36},
        {0x04, 0x11, CHIP_NTAG21X, "NTAG215", 135, 126, 124},
        {0x04, 0x13, CHIP_NTAG21X, "NTAG216", 231, 222, 218},
    };

    // Other major versions are other products (e.g. Ultralight AES, NTAG I2C).
    if (version.vendor == 0x04 && version.majorVersion == 0x01)
    {
        for (const Model &model : models)
        {
            if (model.productType == version.productType &&
                model.storageSize == version.storageSize)
                return &model;
        }
    }
    return nullptr;
}

MifareUltralightEV1Chip::MifareUltralightEV1Chip()
    : MifareUltralightEV1Chip(CHIP_MIFAREULTRALIGHTEV1)
{
}

MifareUltralightEV1Chip::MifareUltralightEV1Chip(std::string ct)
    : MifareUltralightChip(ct)
{
}

std::string MifareUltralightEV1Chip::cardTypeFromVersion(const MifareUltralightVersion &version)
{
    const Model *model = findModel(version);
    return model ? model->cardType : "";
}

void MifareUltralightEV1Chip::setVersion(const MifareUltralightVersion &version)
{
    d_model = findModel(version);
}

bool MifareUltralightEV1Chip::loadModel()
{
    const auto commands = getMifareUltralightEV1Commands();
    if (!d_model && commands)
    {
        try
        {
            setVersion(commands->getVersion());
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::WARNINGS) << "Can't read the version of the card: " << e.what();
        }
    }
    return d_model != nullptr;
}

unsigned short MifareUltralightEV1Chip::getNbBlocks(bool checkOnCard)
{
    if (checkOnCard)
        loadModel();
    return d_model ? d_model->nbblocks : MifareUltralightChip::getNbBlocks(checkOnCard);
}

unsigned short MifareUltralightEV1Chip::getNbDataBlocks()
{
    return loadModel() ? d_model->nbDataBlocks : MifareUltralightChip::getNbDataBlocks();
}

ByteVector MifareUltralightEV1Chip::getLockBits(int page, int &lockBlock)
{
    if (page < 16 || !loadModel() || page >= 4 + d_model->nbUserBlocks)
        return MifareUltralightChip::getLockBits(page, lockBlock);

    // The dynamic lock bytes follow the user memory.
    lockBlock              = 4 + d_model->nbUserBlocks;
    const int pagesPerBit  = d_model->nbUserBlocks > 36 ? 16 : 2;
    const int bit          = (page - 16) / pagesPerBit;
    return singleBit(bit / 8, bit % 8);
}

int MifareUltralightEV1Chip::getPasswordBlock()
{
    EXCEPTION_ASSERT_WITH_LOG(loadModel(), CardException,
                              "The model of the card is unknown.");
    // The PACK is in the last block, right behind the password.
    return d_model->nbblocks - 2;
}

std::string MifareUltralightEV1Chip::getModelName()
{
    return d_model ? d_model->name : MifareUltralightChip::getModelName();
}

bool MifareUltralightEV1Chip::canWriteBlock(int block) const
{
    // Lock bytes, configuration and password are behind the user memory.
    return MifareUltralightChip::canWriteBlock(block) &&
           (!d_model || block < 4 + d_model->nbUserBlocks);
}

std::shared_ptr<CardService>
MifareUltralightEV1Chip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_STORAGE)
        return std::make_shared<MifareUltralightEV1StorageCardService>(
            shared_from_this());
    return MifareUltralightChip::getService(serviceType);
}

std::shared_ptr<AccessInfo> MifareUltralightEV1Chip::createAccessInfo() const
{
    return std::make_shared<MifareUltralightEV1AccessInfo>();
}
}

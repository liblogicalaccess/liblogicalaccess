/**
 * \file mifareultralightccommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight C commands.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightccommands.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcchip.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
std::shared_ptr<MifareUltralightCChip>
MifareUltralightCCommands::getMifareUltralightCChip()
{
    return std::dynamic_pointer_cast<MifareUltralightCChip>(getMifareUltralightChip());
}

void MifareUltralightCCommands::changeKey(std::shared_ptr<TripleDESKey> key)
{
    // An empty key would be written as zeros.
    if (key && !key->isEmpty() && key->getLength() == 16)
    {
        ByteVector buf;
        for (int i = 15; i >= 0; --i)
        {
            buf.push_back(key->getData()[i]);
        }
        writePage(0x2C, ByteVector(buf.begin() + 8, buf.begin() + 12));
        writePage(0x2D, ByteVector(buf.begin() + 12, buf.begin() + 16));
        writePage(0x2E, ByteVector(buf.begin(), buf.begin() + 4));
        writePage(0x2F, ByteVector(buf.begin() + 4, buf.begin() + 8));
    }
}

void MifareUltralightCCommands::authenticate(std::shared_ptr<AccessInfo> aiToUse)
{
    if (aiToUse)
    {
        std::shared_ptr<MifareUltralightCAccessInfo> mAi =
            std::dynamic_pointer_cast<MifareUltralightCAccessInfo>(aiToUse);
        EXCEPTION_ASSERT_WITH_LOG(mAi, std::invalid_argument,
                                  "aiToUse must be a MifareUltralightCAccessInfo.");

        if (mAi->key)
        {
            authenticate(mAi->key);
        }
    }
}

void MifareUltralightCCommands::changeKey(std::shared_ptr<AccessInfo> aiToWrite)
{
    if (aiToWrite)
    {
        std::shared_ptr<MifareUltralightCAccessInfo> mAi =
            std::dynamic_pointer_cast<MifareUltralightCAccessInfo>(aiToWrite);
        EXCEPTION_ASSERT_WITH_LOG(mAi, std::invalid_argument,
                                  "aiToWrite must be a MifareUltralightCAccessInfo.");

        if (mAi->key)
        {
            changeKey(mAi->key);
        }
    }
}
}
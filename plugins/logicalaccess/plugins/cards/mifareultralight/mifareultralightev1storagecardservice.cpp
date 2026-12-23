/**
 * \file mifareultralightev1storagecardservice.cpp
 * \brief Mifare Ultralight EV1 and NTAG21x storage card service.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1storagecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1accessinfo.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
/// The access informations, or null if they have no password.
std::shared_ptr<MifareUltralightEV1AccessInfo>
withPassword(const std::shared_ptr<AccessInfo> &ai)
{
    const auto ev1 = std::dynamic_pointer_cast<MifareUltralightEV1AccessInfo>(ai);
    return ev1 && ev1->password && !ev1->password->isEmpty() ? ev1 : nullptr;
}
}

MifareUltralightEV1StorageCardService::MifareUltralightEV1StorageCardService(
    std::shared_ptr<Chip> chip)
    : MifareUltralightStorageCardService(chip)
{
}

void MifareUltralightEV1StorageCardService::authenticate(
    std::shared_ptr<AccessInfo> aiToUse)
{
    const auto ai = withPassword(aiToUse);
    if (!ai)
        return;

    const auto commands = getMifareUltralightEV1Chip()->getMifareUltralightEV1Commands();
    EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                              "This reader can't send a password to the card.");
    const ByteVector pack = commands->authenticatePassword(ai->password->getData());
    EXCEPTION_ASSERT_WITH_LOG(!ai->pack || ai->pack->isEmpty() ||
                                  ai->pack->getData() == pack,
                              CardException,
                              "The card didn't answer with the expected PACK.");
}

void MifareUltralightEV1StorageCardService::changeAccess(
    std::shared_ptr<AccessInfo> aiToWrite)
{
    const auto ai = withPassword(aiToWrite);
    if (!ai)
        return;

    const auto chip          = getMifareUltralightEV1Chip();
    const int passwordBlock  = chip->getPasswordBlock();
    const auto commands      = chip->getMifareUltralightCommands();
    commands->writePage(passwordBlock, ai->password->getData());
    if (ai->pack && !ai->pack->isEmpty())
    {
        ByteVector page = ai->pack->getData();
        page.resize(4, 0x00); // The end of the page is reserved.
        commands->writePage(passwordBlock + 1, page);
    }
}
}

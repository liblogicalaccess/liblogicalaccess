/**
 * \file mifareultralightaesstoragecardservice.cpp
 * \brief Mifare Ultralight AES storage card service.
 */

#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaesaccessinfo.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
/// The access informations, or null if they have no key.
std::shared_ptr<MifareUltralightAESAccessInfo> withKey(const std::shared_ptr<AccessInfo> &ai)
{
    const auto aes = std::dynamic_pointer_cast<MifareUltralightAESAccessInfo>(ai);
    return aes && aes->key && !aes->key->isEmpty() ? aes : nullptr;
}
}

MifareUltralightAESStorageCardService::MifareUltralightAESStorageCardService(
    std::shared_ptr<Chip> chip)
    : MifareUltralightStorageCardService(chip)
{
}

std::shared_ptr<MifareUltralightAESCommands>
MifareUltralightAESStorageCardService::getCardCommands() const
{
    const auto commands = std::dynamic_pointer_cast<MifareUltralightAESCommands>(
        getChip()->getCommands());
    EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                              "This reader can't use the keys of this card.");
    return commands;
}

void MifareUltralightAESStorageCardService::authenticate(std::shared_ptr<AccessInfo> aiToUse)
{
    if (const auto ai = withKey(aiToUse))
        getCardCommands()->authenticate(
            ai->key, MifareUltralightAESKeyNumber::DataProtection, ai->secureMessaging);
}

void MifareUltralightAESStorageCardService::changeAccess(
    std::shared_ptr<AccessInfo> aiToWrite)
{
    if (const auto ai = withKey(aiToWrite))
        getCardCommands()->changeKey(ai->key);
}
}

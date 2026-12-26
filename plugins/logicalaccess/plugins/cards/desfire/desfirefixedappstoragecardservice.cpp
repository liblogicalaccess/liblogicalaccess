/**
 * \file desfirefixedappstoragecardservice.cpp
 * \brief Storage card service of the cards with a single application created in factory.
 */

#include <logicalaccess/plugins/cards/desfire/desfirefixedappstoragecardservice.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <map>

namespace logicalaccess
{
DESFireFixedAppStorageCardService::DESFireFixedAppStorageCardService(std::shared_ptr<Chip> chip)
    : DESFireStorageCardService(chip)
{
}

std::shared_ptr<DESFireAccessInfo>
DESFireFixedAppStorageCardService::prepareAccessInfo(std::shared_ptr<AccessInfo> ai) const
{
    if (!ai)
        ai = getChip()->createAccessInfo();
    const auto info = std::dynamic_pointer_cast<DESFireAccessInfo>(ai);
    EXCEPTION_ASSERT_WITH_LOG(info, std::invalid_argument,
                              "The access information must be a DESFireAccessInfo.");
    for (const auto &key :
         {info->masterApplicationKey, info->readKey, info->writeKey, info->uidKey})
        if (key)
            key->setKeyType(DF_KEY_AES);
    return info;
}

void DESFireFixedAppStorageCardService::erase()
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "This card cannot be formatted.");
}

void DESFireFixedAppStorageCardService::erase(std::shared_ptr<Location> location,
                                              std::shared_ptr<AccessInfo> aiToUse)
{
    const auto dfLocation = std::dynamic_pointer_cast<DESFireLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(dfLocation, std::invalid_argument,
                              "location must be a DESFireLocation.");

    const auto commands = getDESFireChip()->getDESFireCommands();
    commands->selectApplication(dfLocation->aid);
    const unsigned int length = commands->getFileLength(dfLocation->file);
    EXCEPTION_ASSERT_WITH_LOG(length > dfLocation->byte_, LibLogicalAccessException,
                              "The location is out of the file.");
    writeData(location, aiToUse, nullptr, ByteVector(length - dfLocation->byte_, 0x00),
              CB_DEFAULT);
}

void DESFireFixedAppStorageCardService::writeData(std::shared_ptr<Location> location,
                                                  std::shared_ptr<AccessInfo> aiToUse,
                                                  std::shared_ptr<AccessInfo> aiToWrite,
                                                  const ByteVector &data,
                                                  CardBehavior /*behaviorFlags*/)
{
    const auto dfLocation = std::dynamic_pointer_cast<DESFireLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(dfLocation, std::invalid_argument,
                              "location must be a DESFireLocation.");
    const auto current = prepareAccessInfo(aiToUse);

    // The new keys, by number: a number can only have one key.
    std::map<unsigned char, std::shared_ptr<DESFireKey>> newKeys;
    if (aiToWrite)
    {
        const auto info   = prepareAccessInfo(aiToWrite);
        const auto addKey = [&newKeys](unsigned char keyno, const std::shared_ptr<DESFireKey> &key) {
            if (!key || key->isEmpty() || keyno >= AR_FREE)
                return;
            const auto added = newKeys.insert({keyno, key});
            EXCEPTION_ASSERT_WITH_LOG(added.second || *added.first->second == *key,
                                      std::invalid_argument,
                                      "Keys with the same number must be equal.");
        };
        addKey(0, info->masterApplicationKey);
        addKey(info->writeKeyno, info->writeKey);
        addKey(info->readKeyno, info->readKey);
        addKey(info->uidKeyno, info->uidKey);
    }

    const auto commands = getDESFireChip()->getDESFireCommands();
    const auto crypto   = getDESFireChip()->getCrypto();

    crypto->setDefaultKeysAt(location);
    const auto setKey = [&](unsigned char keyno, const std::shared_ptr<DESFireKey> &key) {
        if (key && !key->isEmpty() && keyno < AR_FREE)
            crypto->setKey(dfLocation->aid, 0, keyno, key);
    };
    retrieveRealUID(dfLocation, current);
    setKey(current->uidKeyno, current->uidKey);
    setKey(current->readKeyno, current->readKey);
    setKey(0, current->masterApplicationKey);
    setKey(current->writeKeyno, current->writeKey);

    commands->selectApplication(dfLocation->aid);
    bool needAuthentication = true;
    const EncryptionMode mode =
        commands->getEncryptionMode(dfLocation->file, false, &needAuthentication);
    if (needAuthentication)
        commands->authenticate(current->writeKeyno);
    commands->writeData(dfLocation->file, dfLocation->byte_, data, mode);

    if (newKeys.empty())
        return;
    // The key 0 changes the others, so it goes last.
    commands->authenticate(0);
    for (auto it = newKeys.rbegin(); it != newKeys.rend(); ++it)
        commands->changeKey(it->first, it->second);
}

ByteVector DESFireFixedAppStorageCardService::readData(std::shared_ptr<Location> location,
                                                       std::shared_ptr<AccessInfo> aiToUse,
                                                       size_t dataLength,
                                                       CardBehavior behaviorFlags)
{
    return DESFireStorageCardService::readData(location, prepareAccessInfo(aiToUse), dataLength,
                                               behaviorFlags);
}
}

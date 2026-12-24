/**
 * \file desfirestoragecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief DESFire storage card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirestoragecardservice.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1location.hpp>
#include <logicalaccess/myexception.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
/**
 * A key number of the application holds one key: the UID key can be one of the other keys, but not
 * replace it.
 */
void checkUIDKey(const DESFireAccessInfo &ai)
{
    if (ai.uidKey->isEmpty())
        return;

    EXCEPTION_ASSERT_WITH_LOG(ai.uidKeyno < AR_FREE, std::invalid_argument,
                              "The UID key number is invalid.");
    EXCEPTION_ASSERT_WITH_LOG(
        (ai.uidKeyno != 0 || *ai.uidKey == *ai.masterApplicationKey) &&
            (ai.uidKeyno != ai.readKeyno || *ai.uidKey == *ai.readKey) &&
            (ai.uidKeyno != ai.writeKeyno || *ai.uidKey == *ai.writeKey),
        std::invalid_argument,
        "UIDKey must be equal to the other keys with the same number.");
}
}

DESFireStorageCardService::DESFireStorageCardService(std::shared_ptr<Chip> chip)
    : StorageCardService(chip)
{
}

void DESFireStorageCardService::retrieveRealUID(std::shared_ptr<DESFireLocation> location,
                                                std::shared_ptr<DESFireAccessInfo> ai,
                                                bool applicationRequired)
{
    if (ai->uidKey->isEmpty() || getDESFireChip()->hasRealUID())
        return;

    const auto commands = getDESFireChip()->getDESFireCommands();
    try
    {
        commands->selectApplication(location->aid);
    }
    catch (const std::exception &)
    {
        if (applicationRequired)
            throw;
        LOG(LogLevel::WARNINGS) << "No application to get the real UID from.";
        return;
    }

    // The commands get the real UID after the first authentication.
    getDESFireChip()->getCrypto()->setKey(location->aid, 0, ai->uidKeyno, ai->uidKey);
    commands->authenticate(ai->uidKeyno);
}

void DESFireStorageCardService::erase()
{
    std::shared_ptr<DESFireCommands> cmd = getDESFireChip()->getDESFireCommands();
    cmd->selectApplication(0);
    cmd->authenticate(0);
    cmd->erase();

    cmd->changeKey(0, std::make_shared<DESFireKey>(std::string(
                          "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00")));
}

void DESFireStorageCardService::erase(std::shared_ptr<Location> location,
                                      std::shared_ptr<AccessInfo> aiToUse)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<DESFireLocation> dfLocation =
        std::dynamic_pointer_cast<DESFireLocation>(location);
    std::shared_ptr<DESFireAccessInfo> dfAiToUse =
        std::dynamic_pointer_cast<DESFireAccessInfo>(aiToUse);

    EXCEPTION_ASSERT_WITH_LOG(dfLocation, std::invalid_argument,
                              "location must be a DESFireLocation.");

    // Format the card if MCK specified.
    if (!dfAiToUse->masterCardKey->isEmpty())
    {
        retrieveRealUID(dfLocation, dfAiToUse, false);
        getDESFireChip()->getCrypto()->setKey(0, 0, 0, dfAiToUse->masterCardKey);
        getDESFireChip()->getDESFireCommands()->selectApplication(0);
        getDESFireChip()->getDESFireCommands()->authenticate(0);
        getDESFireChip()->getDESFireCommands()->erase();
    }
    // Format the application if MAK specified.
    else if (!dfAiToUse->masterApplicationKey->isEmpty())
    {
        retrieveRealUID(dfLocation, dfAiToUse);
        getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0, 0,
                                              dfAiToUse->masterApplicationKey);

        getDESFireChip()->getDESFireCommands()->selectApplication(dfLocation->aid);
        getDESFireChip()->getDESFireCommands()->authenticate(0);

        ByteVector files = getDESFireChip()->getDESFireCommands()->getFileIDs();
        for (ByteVector::const_iterator file = files.cbegin(); (file != files.cend());
             ++file)
        {
            getDESFireChip()->getDESFireCommands()->deleteFile(*file);
        }

        // The key type is the one of the application, it cannot be changed.
        getDESFireChip()->getDESFireCommands()->changeKey(
            0, DESFireCrypto::getDefaultKey(
                   dfAiToUse->masterApplicationKey->getKeyType()));
    }
    // Otherwise format the file.
    else
    {
        getDESFireChip()->getDESFireCommands()->selectApplication(dfLocation->aid);

        size_t fileLength = getDESFireChip()->getDESFireCommands()->getFileLength(
            static_cast<unsigned char>(dfLocation->file));
        ByteVector buf(fileLength, 0x00);

        std::shared_ptr<AccessInfo> ai;
        writeData(location, aiToUse, ai, buf, CB_DEFAULT);
    }
}

void DESFireStorageCardService::writeData(std::shared_ptr<Location> location,
                                          std::shared_ptr<AccessInfo> aiToUse,
                                          std::shared_ptr<AccessInfo> aiToWrite,
                                          const ByteVector &data,
                                          CardBehavior /*behaviorFlags*/)
{
    LOG(LogLevel::INFOS) << "Starting write data...";

    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<DESFireLocation> dfLocation =
        std::dynamic_pointer_cast<DESFireLocation>(location);
    std::shared_ptr<DESFireAccessInfo> dfAiToUse =
        std::dynamic_pointer_cast<DESFireAccessInfo>(aiToUse);
    std::shared_ptr<DESFireAccessInfo> dfAiToWrite =
        std::dynamic_pointer_cast<DESFireAccessInfo>(aiToWrite);

    EXCEPTION_ASSERT_WITH_LOG(dfLocation, std::invalid_argument,
                              "location must be a DESFireLocation.");

    if (aiToUse != nullptr)
    {
        EXCEPTION_ASSERT_WITH_LOG(dfAiToUse, std::invalid_argument,
                                  "aiToUse must be a DESFireAccessInfo.");
    }
    else
    {
        dfAiToUse =
            std::dynamic_pointer_cast<DESFireAccessInfo>(getChip()->createAccessInfo());
    }

    if (aiToWrite)
    {
        EXCEPTION_ASSERT_WITH_LOG(dfAiToWrite, std::invalid_argument,
                                  "aiToWrite must be a DESFireAccessInfo.");
    }

    // AccessInfo sanity check
    if (dfAiToUse->writeKeyno == 0 && !dfAiToUse->writeKey->isEmpty() && !dfAiToUse->masterApplicationKey->isEmpty())
    {
        EXCEPTION_ASSERT_WITH_LOG(*dfAiToUse->writeKey == *dfAiToUse->masterApplicationKey,
            std::invalid_argument,
            "WriteKey and MasterApplicationKey must be equal if WriteKey number is 0");
    }
    if (dfAiToUse->readKeyno == 0 && dfAiToUse->readKey->isEmpty() && dfAiToUse->masterApplicationKey->isEmpty())
    {
        EXCEPTION_ASSERT_WITH_LOG(*dfAiToUse->readKey == *dfAiToUse->masterApplicationKey,
                                  std::invalid_argument,
                                  "ReadKey and MasterApplicationKey must be equal if ReadKey number is 0");
    }
    if (dfAiToWrite)
    {
        checkUIDKey(*dfAiToWrite);
    }

    // The application may have to be created.
    retrieveRealUID(dfLocation, dfAiToUse, !dfAiToWrite);

    getDESFireChip()->getCrypto()->clearKeys();

    if (!dfAiToUse->masterCardKey->isEmpty())
    {
        getDESFireChip()->getCrypto()->setKey(0, 0, 0, dfAiToUse->masterCardKey);
    }
    else
    {
        getDESFireChip()->getCrypto()->setKey(
            0, 0, 0, std::make_shared<DESFireKey>(
                         std::string("00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00")));
    }

    getDESFireChip()->getDESFireCommands()->selectApplication(0);

    bool createArbo = true;
    try
    {
        getDESFireChip()->getDESFireCommands()->authenticate(0);

        // Create application if doesn't exist
        std::vector<unsigned int> aids =
            getDESFireChip()->getDESFireCommands()->getApplicationIDs();

        if (aiToWrite)
        {
            for (std::vector<unsigned int>::const_iterator aid = aids.cbegin();
                 (aid != aids.cend()) && createArbo; ++aid)
            {
                createArbo = (*aid != dfLocation->aid);
            }
        }
    }
    catch (std::exception &)
    {
    }

    try
    {
        if (createArbo && dfAiToWrite)
        {
            int maxNbKeys = 0;
            if (dfAiToWrite->readKeyno > dfAiToWrite->writeKeyno)
            {
                if (dfAiToWrite->readKeyno < 0xe)
                {
                    maxNbKeys = dfAiToWrite->readKeyno + 1;
                }
            }

            if (maxNbKeys == 0)
            {
                if (dfAiToWrite->writeKeyno < 0xe)
                {
                    maxNbKeys = dfAiToWrite->writeKeyno + 1;
                }
            }

            if (maxNbKeys == 0)
            {
                maxNbKeys = 1;
            }

            if (!dfAiToWrite->uidKey->isEmpty())
            {
                maxNbKeys = (std::max)(maxNbKeys, dfAiToWrite->uidKeyno + 1);
            }

            getDESFireChip()->getDESFireCommands()->createApplication(
                dfLocation, KS_DEFAULT, maxNbKeys);
        }
    }
    catch (std::exception &)
    {
        createArbo = false;
    }

    getDESFireChip()->getDESFireCommands()->selectApplication(dfLocation);
    DESFireKeyType cryptoMethod = DF_KEY_DES;
    if (std::dynamic_pointer_cast<DESFireEV1Location>(dfLocation))
    {
        cryptoMethod =
            std::dynamic_pointer_cast<DESFireEV1Location>(dfLocation)->cryptoMethod;
    }

    // The keys of an application created above are the default ones.
    const bool applicationCreated = createArbo && dfAiToWrite;
    if (!applicationCreated && !dfAiToUse->uidKey->isEmpty())
    {
        getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0, dfAiToUse->uidKeyno,
                                              dfAiToUse->uidKey);
    }

    if (!dfAiToUse->masterApplicationKey->isEmpty())
    {
        dfAiToUse->masterApplicationKey->setKeyType(cryptoMethod);
        getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0, 0,
                                              dfAiToUse->masterApplicationKey);
    }
    else
    {
        if (!createArbo)
        {
            getDESFireChip()->getCrypto()->setKey(
                dfLocation->aid, 0, 0,
                getDESFireChip()->getCrypto()->getDefaultKey(cryptoMethod));
        }
    }

    if (!dfAiToUse->writeKey->isEmpty())
    {
        dfAiToUse->writeKey->setKeyType(cryptoMethod);
        getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0, dfAiToUse->writeKeyno,
                                              dfAiToUse->writeKey);
    }

    if (!dfAiToUse->readKey->isEmpty())
    {
        dfAiToUse->readKey->setKeyType(cryptoMethod);
        getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0, dfAiToUse->readKeyno,
                                              dfAiToUse->readKey);
    }

    DESFireKeySettings appKeySettings = KS_DEFAULT;

    bool needLoadKey = true;
    createArbo       = true;
    try
    {
        getDESFireChip()->getDESFireCommands()->authenticate(0);

        unsigned char appMaxNbKeys = 3;
        getDESFireChip()->getDESFireCommands()->getKeySettings(appKeySettings,
                                                               appMaxNbKeys);
        ByteVector files = getDESFireChip()->getDESFireCommands()->getFileIDs();

        if (aiToWrite)
        {
            for (ByteVector::const_iterator file = files.cbegin();
                 (file != files.cend()) && createArbo; ++file)
            {
                createArbo = (*file != dfLocation->file);
            }
        }
    }
    catch (std::exception &)
    {
    }

    try
    {
        if (createArbo && dfAiToWrite)
        {
            DESFireAccessRights rights;
            rights.readAccess  = (TaskAccessRights)dfAiToWrite->readKeyno;  // AR_KEY1
            rights.writeAccess = (TaskAccessRights)dfAiToWrite->writeKeyno; // AR_KEY2;
            rights.readAndWriteAccess =
                (TaskAccessRights)dfAiToWrite->writeKeyno; // AR_KEY2
            rights.changeAccess = (TaskAccessRights)dfAiToWrite->writeKeyno;

            dfAiToUse->writeKeyno = dfAiToWrite->writeKeyno;

            if (dfLocation->securityLevel == CM_UNKNOWN)
            {
                dfLocation->securityLevel = CM_ENCRYPT;
            }

            getDESFireChip()->getDESFireCommands()->createStdDataFile(
                dfLocation, rights, (int)(data.size() + dfLocation->byte_));
            needLoadKey = false;
        }
    }
    catch (std::exception &)
    {
    }

    if (needLoadKey && !dfAiToUse->writeKey->isEmpty() && dfAiToUse->writeKeyno != 0)
    {
        getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0, dfAiToUse->writeKeyno,
                                              dfAiToUse->writeKey);
    }

    needLoadKey            = true;
    EncryptionMode encMode = dfLocation->securityLevel;

    if (encMode == CM_UNKNOWN)
    {
        encMode = getDESFireChip()->getDESFireCommands()->getEncryptionMode(
            static_cast<unsigned char>(dfLocation->file), false, &needLoadKey);
    }

    if (needLoadKey)
    {
            getDESFireChip()->getDESFireCommands()->authenticate(dfAiToUse->writeKeyno);
    }

    getDESFireChip()->getDESFireCommands()->writeData(dfLocation->file, dfLocation->byte_,
                                                      data, encMode);

    // Write access informations too
    if (aiToWrite)
    {
        LOG(LogLevel::INFOS) << "Starting to change keys...";

        bool changeKeys = ((appKeySettings & KS_CHANGE_KEY_WITH_TARGETED_KEYNO) ==
                           KS_CHANGE_KEY_WITH_TARGETED_KEYNO);

        if (!changeKeys)
        {
            try
            {
                getDESFireChip()->getDESFireCommands()->authenticate(0);
                changeKeys = true;
            }
            catch (std::exception &)
            {
                changeKeys = false;
            }
        }
        if (changeKeys)
        {
            const auto changeApplicationKey = [&](const std::string &name, unsigned char keyno,
                                                  std::shared_ptr<DESFireKey> currentKey,
                                                  std::shared_ptr<DESFireKey> newKey) {
                if (newKey->isEmpty() || currentKey == newKey)
                    return;

                try
                {
                    if (appKeySettings & KS_CHANGE_KEY_WITH_TARGETED_KEYNO)
                    {
                        getDESFireChip()->getDESFireCommands()->authenticate(keyno);
                    }

                    LOG(LogLevel::INFOS) << "Changing key: " << name << ".";
                    getDESFireChip()->getDESFireCommands()->changeKey(keyno, newKey);
                }
                catch (std::exception &ex)
                {
                    THROW_EXCEPTION_WITH_LOG(CardException, name + ": " + ex.what());
                }
            };

            // The key 0 is the master application key, changed last.
            if (dfAiToWrite->writeKeyno != 0)
                changeApplicationKey("Write key", dfAiToWrite->writeKeyno,
                                     dfAiToUse->writeKey, dfAiToWrite->writeKey);
            if (dfAiToWrite->readKeyno != 0)
                changeApplicationKey("Read key", dfAiToWrite->readKeyno,
                                     dfAiToUse->readKey, dfAiToWrite->readKey);
            // Already changed if it is one of the other keys.
            if (dfAiToWrite->uidKeyno != 0 &&
                dfAiToWrite->uidKeyno != dfAiToWrite->writeKeyno &&
                dfAiToWrite->uidKeyno != dfAiToWrite->readKeyno)
                changeApplicationKey("UID key", dfAiToWrite->uidKeyno, dfAiToUse->uidKey,
                                     dfAiToWrite->uidKey);
            changeApplicationKey("Master application key", 0,
                                 dfAiToUse->masterApplicationKey,
                                 dfAiToWrite->masterApplicationKey);

            if (!dfAiToWrite->masterCardKey->isEmpty() &&
                dfAiToUse->masterCardKey != dfAiToWrite->masterCardKey)
            {
                try
                {
                    getDESFireChip()->getDESFireCommands()->selectApplication(0x00);
                    getDESFireChip()->getDESFireCommands()->authenticate(0);

                    LOG(LogLevel::INFOS)
                        << "Changing masterCardKey. div? "
                        << (dfAiToWrite->masterCardKey->getKeyDiversification() ==
                            nullptr);
                    getDESFireChip()->getDESFireCommands()->changeKey(
                        0, dfAiToWrite->masterCardKey);
                }
                catch (std::exception &ex)
                {
                    THROW_EXCEPTION_WITH_LOG(
                        CardException, std::string("Master card key: ") + ex.what());
                }
            }
        }
    }
}

ByteVector DESFireStorageCardService::readData(std::shared_ptr<Location> location,
                                               std::shared_ptr<AccessInfo> aiToUse,
                                               size_t dataLength,
                                               CardBehavior /*behaviorFlags*/)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<DESFireLocation> dfLocation =
        std::dynamic_pointer_cast<DESFireLocation>(location);
    std::shared_ptr<DESFireAccessInfo> dfAiToUse =
        std::dynamic_pointer_cast<DESFireAccessInfo>(aiToUse);

    EXCEPTION_ASSERT_WITH_LOG(dfLocation, std::invalid_argument,
                              "location must be a DESFireLocation.");
    if (aiToUse)
    {
        EXCEPTION_ASSERT_WITH_LOG(dfAiToUse, std::invalid_argument,
                                  "aiToUse must be a DESFireAccessInfo.");
    }
    else
    {
        dfAiToUse =
            std::dynamic_pointer_cast<DESFireAccessInfo>(getChip()->createAccessInfo());
    }

    getDESFireChip()->getCrypto()->setDefaultKeysAt(dfLocation);

    getDESFireChip()->getDESFireCommands()->selectApplication(dfLocation);

    bool needLoadKey       = true;
    EncryptionMode encMode = dfLocation->securityLevel;
    if (encMode == CM_UNKNOWN || encMode == CM_PLAIN)
    {
        encMode = getDESFireChip()->getDESFireCommands()->getEncryptionMode(
            static_cast<unsigned char>(dfLocation->file), true, &needLoadKey);
    }

    if (needLoadKey)
    {
        retrieveRealUID(dfLocation, dfAiToUse);

        if (dfAiToUse->readKey && !dfAiToUse->readKey->isEmpty())
        {
            getDESFireChip()->getCrypto()->setKey(
                dfLocation->aid, 0, dfAiToUse->readKeyno, dfAiToUse->readKey);
        }
        else if (dfAiToUse->readKeyno == AR_KEY0 && dfAiToUse->masterApplicationKey &&
                 !dfAiToUse->masterApplicationKey->isEmpty())
        {
            getDESFireChip()->getCrypto()->setKey(dfLocation->aid, 0,
                                                  dfAiToUse->readKeyno,
                                                  dfAiToUse->masterApplicationKey);
        }

        getDESFireChip()->getDESFireCommands()->authenticate(dfAiToUse->readKeyno);
    }

    auto ret = getDESFireChip()->getDESFireCommands()->readData(
        dfLocation->file, dfLocation->byte_, (int)(dataLength), encMode);

    return ret;
}

ByteVector
    DESFireStorageCardService::readDataHeader(std::shared_ptr<Location> /*location*/,
                                              std::shared_ptr<AccessInfo> /*aiToUse*/)
{
    return {};
}
}
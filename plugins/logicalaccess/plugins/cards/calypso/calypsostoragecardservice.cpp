/**
 * \file calypsostoragecardservice.cpp
 * \brief Storage card service of the Calypso cards.
 */

#include <logicalaccess/plugins/cards/calypso/calypsostoragecardservice.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsoaccessinfo.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsochip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsolocation.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
/// Do an operation on a file, in a secure session if there is a SAM.
template <typename Operation>
void useFile(const std::shared_ptr<Chip> &chip, const std::shared_ptr<Location> &location,
             const std::shared_ptr<AccessInfo> &accessInfo, const Operation &operation)
{
    const auto file = std::dynamic_pointer_cast<CalypsoLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(file, std::invalid_argument,
                              "location must be a CalypsoLocation.");
    const auto access = std::dynamic_pointer_cast<CalypsoAccessInfo>(accessInfo);
    EXCEPTION_ASSERT_WITH_LOG(!accessInfo || access, std::invalid_argument,
                              "aiToUse must be a CalypsoAccessInfo.");
    const auto commands = std::dynamic_pointer_cast<CalypsoCommands>(chip->getCommands());
    EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                              "The chip has no Calypso commands.");

    if (!file->aid.empty())
        commands->selectApplication(file->aid);
    if (!access || !access->keyStorage)
    {
        operation(*commands, *file);
        return;
    }

    commands->openSecureSession(access->level, access->keyStorage);
    try
    {
        operation(*commands, *file);
    }
    catch (const std::exception &)
    {
        commands->cancelSecureSession();
        throw;
    }
    commands->closeSecureSession();
}
}

CalypsoStorageCardService::CalypsoStorageCardService(std::shared_ptr<Chip> chip)
    : StorageCardService(chip)
{
}

void CalypsoStorageCardService::erase(std::shared_ptr<Location> location,
                                      std::shared_ptr<AccessInfo> aiToUse)
{
    useFile(getChip(), location, aiToUse,
            [](CalypsoCommands &commands, const CalypsoLocation &file) {
                EXCEPTION_ASSERT_WITH_LOG(file.record != 0, LibLogicalAccessException,
                                          "Only a record of a Calypso card can be erased.");
                const auto size = commands.readRecord(file.sfi, file.record).size();
                commands.updateRecord(file.sfi, file.record, ByteVector(size, 0x00));
            });
}

void CalypsoStorageCardService::writeData(std::shared_ptr<Location> location,
                                          std::shared_ptr<AccessInfo> aiToUse,
                                          std::shared_ptr<AccessInfo> aiToWrite,
                                          const ByteVector &data, CardBehavior)
{
    if (aiToWrite)
        LOG(LogLevel::WARNINGS) << "The access conditions of a Calypso file can't be changed.";
    useFile(getChip(), location, aiToUse,
            [&data](CalypsoCommands &commands, const CalypsoLocation &file) {
                if (file.record == 0)
                    commands.updateBinary(file.sfi, file.offset, data);
                else
                    commands.updateRecord(file.sfi, file.record, data);
            });
}

ByteVector CalypsoStorageCardService::readData(std::shared_ptr<Location> location,
                                               std::shared_ptr<AccessInfo> aiToUse,
                                               size_t length, CardBehavior behaviorFlags)
{
    ByteVector data;
    useFile(getChip(), location, aiToUse,
            [&](CalypsoCommands &commands, const CalypsoLocation &file) {
                if (file.record == 0)
                {
                    data = commands.readBinary(file.sfi, file.offset, length);
                    return;
                }
                unsigned int record = file.record;
                do
                {
                    EXCEPTION_ASSERT_WITH_LOG(record <= 0xFF, LibLogicalAccessException,
                                              "The length is over the end of the file.");
                    const auto part =
                        commands.readRecord(file.sfi, static_cast<unsigned char>(record++));
                    EXCEPTION_ASSERT_WITH_LOG(!part.empty(), LibLogicalAccessException,
                                              "The record is empty.");
                    data.insert(data.end(), part.begin(), part.end());
                } while ((behaviorFlags & CB_AUTOSWITCHAREA) && data.size() < length);
                if (length != 0 && data.size() > length)
                    data.resize(length);
            });
    return data;
}

ByteVector CalypsoStorageCardService::readDataHeader(std::shared_ptr<Location>,
                                                     std::shared_ptr<AccessInfo>)
{
    return {};
}
}

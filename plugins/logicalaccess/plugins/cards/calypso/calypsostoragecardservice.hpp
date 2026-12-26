/**
 * \file calypsostoragecardservice.hpp
 * \brief Storage card service of the Calypso cards.
 */

#ifndef LOGICALACCESS_CALYPSOSTORAGECARDSERVICE_HPP
#define LOGICALACCESS_CALYPSOSTORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/calypso/lla_cards_calypso_api.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

namespace logicalaccess
{
/**
 * \brief Read and write the files of a Calypso card, with a CalypsoLocation.
 *
 * With a CalypsoAccessInfo that has a SAM, each operation is done in a secure session. To do
 * several ones in the same session, use CalypsoCommands.
 */
class LLA_CARDS_CALYPSO_API CalypsoStorageCardService : public StorageCardService
{
  public:
    explicit CalypsoStorageCardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return "CalypsoStorage";
    }

    /**
     * \brief Fill a record with null bytes.
     */
    void erase(std::shared_ptr<Location> location,
               std::shared_ptr<AccessInfo> aiToUse) override;

    /**
     * \param aiToWrite Not used: the access conditions of the files can't be changed.
     */
    void writeData(std::shared_ptr<Location> location, std::shared_ptr<AccessInfo> aiToUse,
                   std::shared_ptr<AccessInfo> aiToWrite, const ByteVector &data,
                   CardBehavior behaviorFlags) override;

    /**
     * \param behaviorFlags With CB_AUTOSWITCHAREA, the next records are read too if the
     * record is shorter than length.
     */
    ByteVector readData(std::shared_ptr<Location> location,
                        std::shared_ptr<AccessInfo> aiToUse, size_t length,
                        CardBehavior behaviorFlags) override;

    ByteVector readDataHeader(std::shared_ptr<Location> location,
                              std::shared_ptr<AccessInfo> aiToUse) override;
};
}

#endif /* LOGICALACCESS_CALYPSOSTORAGECARDSERVICE_HPP */

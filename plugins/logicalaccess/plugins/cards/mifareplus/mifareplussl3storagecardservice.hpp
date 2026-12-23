/**
 * \file mifareplussl3storagecardservice.hpp
 * \brief Storage service for a MifarePlus in security level 3.
 */

#ifndef LOGICALACCESS_MIFAREPLUSSL3STORAGECARDSERVICE_HPP
#define LOGICALACCESS_MIFAREPLUSSL3STORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/mifare/mifarelocation.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3accessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3commands.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

namespace logicalaccess
{
#define STORAGECARDSERVICE_MIFARE_PLUS_SL3 "MifarePlusStorageSL3"

/**
 * Reads and writes the data blocks of a MifarePlus in security level 3.
 *
 * Locations are MifareLocation objects and access informations are
 * MifarePlusSL3AccessInfo objects. Everything is exchanged encrypted and MACed. The MAD is
 * not supported.
 */
class LLA_CARDS_MIFAREPLUS_API MifarePlusSL3StorageCardService : public StorageCardService
{
  public:
    explicit MifarePlusSL3StorageCardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return STORAGECARDSERVICE_MIFARE_PLUS_SL3;
    }

    /**
     * Writes zeroes from the location to the last data block of the sector. The keys and
     * the access conditions are kept.
     */
    void erase(std::shared_ptr<Location> location,
               std::shared_ptr<AccessInfo> aiToUse) override;

    /**
     * Writes the data. The bytes of a block that are not covered by the data are kept.
     *
     * When aiToWrite has at least one key, the non-empty keys, the access bits and the
     * general purpose byte are then written to every sector that received data.
     */
    void writeData(std::shared_ptr<Location> location, std::shared_ptr<AccessInfo> aiToUse,
                   std::shared_ptr<AccessInfo> aiToWrite, const ByteVector &data,
                   CardBehavior behaviorFlags) override;

    ByteVector readData(std::shared_ptr<Location> location,
                        std::shared_ptr<AccessInfo> aiToUse, size_t length,
                        CardBehavior behaviorFlags) override;

    /**
     * Returns the sector trailer.
     */
    ByteVector readDataHeader(std::shared_ptr<Location> location,
                              std::shared_ptr<AccessInfo> aiToUse) override;
};
}

#endif /* LOGICALACCESS_MIFAREPLUSSL3STORAGECARDSERVICE_HPP */

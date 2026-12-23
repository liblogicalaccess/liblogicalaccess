/**
 * \file iso15693storagecardservice.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ISO15693 storage card service.
 */

#ifndef LOGICALACCESS_ISO15693STORAGECARDSERVICE_HPP
#define LOGICALACCESS_ISO15693STORAGECARDSERVICE_HPP

#include <logicalaccess/services/storage/storagecardservice.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>

namespace logicalaccess
{
class ISO15693Chip;

#define STORAGECARDSERVICE_ISO15693 "ISO15693Storage"

/**
 * \brief The ISO15693 storage card service base class.
 */
class LLA_CARDS_ISO15693_API ISO15693StorageCardService : public StorageCardService
{
  public:
    /**
     * \brief Constructor.
     */
    explicit ISO15693StorageCardService(std::shared_ptr<Chip> chip);

    /**
     * \brief Destructor.
     */
    virtual ~ISO15693StorageCardService();

    std::string getCSType() override
    {
        return STORAGECARDSERVICE_ISO15693;
    }

    /**
     * \brief Write zeros in the block of the location.
     * \param location The data location.
     * \param aiToUse The key's informations to use to delete.
     */
    void erase(std::shared_ptr<Location> location,
               std::shared_ptr<AccessInfo> aiToUse) override;

    /**
     * \brief Write data from the block of the location, on as many blocks as needed. The
     * bytes of the last block that are not covered by the data are kept.
     * \param location The data location.
     * \param aiToUse The key's informations to use for write access.
     * \param aiToWrite The key's informations to change.
     * \param data Data to write.
     * \param behaviorFlags Flags which determines the behavior.
     */
    void writeData(std::shared_ptr<Location> location,
                   std::shared_ptr<AccessInfo> aiToUse,
                   std::shared_ptr<AccessInfo> aiToWrite, const ByteVector &data,
                   CardBehavior behaviorFlags) override;

    /**
     * \brief Read data from the block of the location, on as many blocks as needed.
     * \param location The data location.
     * \param aiToUse The key's informations to use for write access.
     * \param length to read.
     * \param behaviorFlags Flags which determines the behavior.
             * \return Data readed
     */
    ByteVector readData(std::shared_ptr<Location> location,
                        std::shared_ptr<AccessInfo> aiToUse, size_t dataLength,
                        CardBehavior behaviorFlags) override;

    /**
     * \brief Read data header on a specific location, using given keys.
     * \param location The data location.
     * \param aiToUse The key's informations to use.
     * \param data Will contain data after reading.
     * \param dataLength Data's length to read.
     * \return Data header length.
     */
    ByteVector readDataHeader(std::shared_ptr<Location> location,
                              std::shared_ptr<AccessInfo> aiToUse) override;

    /**
     * \brief Get the size of the blocks of the card.
     * \param block A block to read if the card doesn't give its memory size.
     */
    size_t getBlockSize(size_t block);

  protected:
    std::shared_ptr<ISO15693Chip> getISO15693Chip() const
    {
        return std::dynamic_pointer_cast<ISO15693Chip>(getChip());
    }

    /**
     * \brief Get the commands of the chip. Throws if the reader doesn't have any.
     */
    std::shared_ptr<ISO15693Commands> getCommands() const;

    /**
     * \brief Get the block of a location. Throws if it isn't the location of a block.
     */
    static size_t getFirstBlock(std::shared_ptr<Location> location);

    ByteVector readBlock(size_t block, size_t blockSize);

  private:
    /** \brief The size of the blocks, 0 if it isn't known yet. */
    size_t blockSize_ = 0;
};
}

#endif
/**
 * \file felicalitestoragecardservice.hpp
 * \brief FeliCa Lite and FeliCa Lite-S storage card service.
 */

#ifndef LOGICALACCESS_FELICALITESTORAGECARDSERVICE_HPP
#define LOGICALACCESS_FELICALITESTORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>
#include <logicalaccess/plugins/cards/felica/felicastoragecardservice.hpp>

namespace logicalaccess
{
#define STORAGECARDSERVICE_FELICALITE "FeliCaLiteStorage"

/**
 * \brief The storage service of the FeliCa Lite and Lite-S.
 *
 * With a key in the access informations, the card is authenticated and the data are
 * protected by a MAC. Without it, they are read and written as on any FeliCa.
 */
class LLA_CARDS_FELICA_API FeliCaLiteStorageCardService : public FeliCaStorageCardService
{
  public:
    explicit FeliCaLiteStorageCardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return STORAGECARDSERVICE_FELICALITE;
    }

    /**
     * \brief Write data.
     * \param location The first block.
     * \param aiToUse The card key, or nothing.
     * \param aiToWrite The new card key, or nothing to keep it.
     * \param data The data. The last block is completed with zeros.
     * \param behaviorFlags CB_AUTOSWITCHAREA to write several blocks.
     */
    void writeData(std::shared_ptr<Location> location, std::shared_ptr<AccessInfo> aiToUse,
                   std::shared_ptr<AccessInfo> aiToWrite, const ByteVector &data,
                   CardBehavior behaviorFlags) override;

    /**
     * \brief Read data.
     * \param location The first block.
     * \param aiToUse The card key, or nothing.
     * \param length The length to read.
     * \param behaviorFlags CB_AUTOSWITCHAREA to read several blocks.
     */
    ByteVector readData(std::shared_ptr<Location> location,
                        std::shared_ptr<AccessInfo> aiToUse, size_t length,
                        CardBehavior behaviorFlags) override;

  private:
    /** \brief Get the security features of the card. */
    std::shared_ptr<FeliCaLiteCommands> getLite() const;

    /**
     * \brief Authenticate the card, and also the reader if some blocks need it.
     */
    void authenticate(const std::shared_ptr<TripleDESKey> &key,
                      const std::vector<unsigned short> &blocks, bool write);
};
}

#endif /* LOGICALACCESS_FELICALITESTORAGECARDSERVICE_HPP */

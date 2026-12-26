/**
 * \file desfirefixedappstoragecardservice.hpp
 * \brief Storage card service of the cards with a single application created in factory.
 */

#ifndef LOGICALACCESS_DESFIREFIXEDAPPSTORAGECARDSERVICE_HPP
#define LOGICALACCESS_DESFIREFIXEDAPPSTORAGECARDSERVICE_HPP

#include <logicalaccess/plugins/cards/desfire/desfirestoragecardservice.hpp>

namespace logicalaccess
{
/**
 * \brief Same as the DESFire one, but the application and its files already exist and can't be
 * created nor deleted.
 */
class LLA_CARDS_DESFIRE_API DESFireFixedAppStorageCardService : public DESFireStorageCardService
{
  public:
    using DESFireStorageCardService::erase;

    explicit DESFireFixedAppStorageCardService(std::shared_ptr<Chip> chip);

    /**
     * \brief Not possible with these cards.
     * \throw LibLogicalAccessException always.
     */
    void erase() override;

    /**
     * \brief Fill the file with zeros. The keys are not changed.
     */
    void erase(std::shared_ptr<Location> location,
               std::shared_ptr<AccessInfo> aiToUse) override;

    /**
     * \brief Write a file, then change the keys if aiToWrite has some.
     *
     * The access rights of the file are not changed: the key numbers must match them.
     */
    void writeData(std::shared_ptr<Location> location, std::shared_ptr<AccessInfo> aiToUse,
                   std::shared_ptr<AccessInfo> aiToWrite, const ByteVector &data,
                   CardBehavior behaviorFlags) override;

    ByteVector readData(std::shared_ptr<Location> location,
                        std::shared_ptr<AccessInfo> aiToUse, size_t dataLength,
                        CardBehavior behaviorFlags) override;

  private:
    /// Check the access information, and make all its keys AES ones.
    std::shared_ptr<DESFireAccessInfo> prepareAccessInfo(std::shared_ptr<AccessInfo> ai) const;
};
}

#endif /* LOGICALACCESS_DESFIREFIXEDAPPSTORAGECARDSERVICE_HPP */

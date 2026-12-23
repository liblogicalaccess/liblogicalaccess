/**
 * \file twicstoragecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Twic storage card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/twic/twicstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>

namespace logicalaccess
{
TwicStorageCardService::TwicStorageCardService(std::shared_ptr<Chip> chip)
    : ISO7816StorageCardService(chip)
{
}

TwicStorageCardService::~TwicStorageCardService()
{
}

ByteVector TwicStorageCardService::readData(std::shared_ptr<Location> location,
                                            std::shared_ptr<AccessInfo> aiToUse,
                                            size_t length, CardBehavior behaviorFlags)
{
    ByteVector result;
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<ISO7816Location> icISOLocation =
        std::dynamic_pointer_cast<ISO7816Location>(location);
    std::shared_ptr<TwicLocation> icLocation =
        std::dynamic_pointer_cast<TwicLocation>(location);

    if (icISOLocation)
    {
        return ISO7816StorageCardService::readData(location, aiToUse, length,
                                                   behaviorFlags);
    }
    EXCEPTION_ASSERT_WITH_LOG(icLocation, std::invalid_argument,
                              "location must be a TwicLocation or ISO7816Location.");

    auto commands = getTwicChip()->getTwicCommands();
    commands->selectTWICApplication();
    result = commands->getISO7816Commands()->getDataList(icLocation->dataObject, 0);
    if (icLocation->tag != 0x00)
    {
        // A tag is specified, the user want to get only the tag's data.
        result = PIVDataObject(static_cast<uint32_t>(icLocation->dataObject), result)
                     .get(icLocation->tag);
    }
    return result;
}
}

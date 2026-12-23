/**
 * \file cps3storagecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 storage card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3storagecardservice.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3location.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816location.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
CPS3StorageCardService::CPS3StorageCardService(std::shared_ptr<Chip> chip)
    : ISO7816StorageCardService(chip)
{
}

CPS3StorageCardService::~CPS3StorageCardService()
{
}

ByteVector CPS3StorageCardService::readData(std::shared_ptr<Location> location,
                                            std::shared_ptr<AccessInfo> aiToUse,
                                            size_t length, CardBehavior behaviorFlags)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    if (std::dynamic_pointer_cast<ISO7816Location>(location))
        return ISO7816StorageCardService::readData(location, aiToUse, length, behaviorFlags);

    std::shared_ptr<CPS3Location> icLocation =
        std::dynamic_pointer_cast<CPS3Location>(location);

    EXCEPTION_ASSERT_WITH_LOG(icLocation, std::invalid_argument,
                              "location must be a CPS3Location or ISO7816Location.");

    EXCEPTION_ASSERT_WITH_LOG(icLocation->fileid != 0, std::invalid_argument,
                              "Please specify a file.");

    const auto commands = getCPS3Chip()->getCPS3Commands();
    EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                              "The chip has no CPS3 commands.");
    return commands->readFile(icLocation->directory, icLocation->fileid, 0, length);
}
}
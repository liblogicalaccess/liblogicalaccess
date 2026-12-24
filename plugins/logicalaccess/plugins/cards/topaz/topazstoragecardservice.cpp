/**
 * \file topazstoragecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Topaz storage card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/topaz/topazstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>
#include <logicalaccess/plugins/cards/topaz/topazaccessinfo.hpp>

#include <algorithm>

namespace logicalaccess
{
TopazStorageCardService::TopazStorageCardService(std::shared_ptr<Chip> chip)
    : StorageCardService(chip)
{
}

TopazStorageCardService::~TopazStorageCardService()
{
}

void TopazStorageCardService::erase(std::shared_ptr<Location> location,
                                    std::shared_ptr<AccessInfo> aiToUse)
{
    std::shared_ptr<TopazLocation> mLocation =
        std::dynamic_pointer_cast<TopazLocation>(location);
    if (!mLocation)
    {
        return;
    }

    ByteVector zeroblock(8, 0x00);

    writeData(location, aiToUse, std::shared_ptr<AccessInfo>(), zeroblock, CB_DEFAULT);
}

void TopazStorageCardService::writeData(std::shared_ptr<Location> location,
                                        std::shared_ptr<AccessInfo> /*aiToUse*/,
                                        std::shared_ptr<AccessInfo> aiToWrite,
                                        const ByteVector &data,
                                        CardBehavior behaviorFlags)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<TopazLocation> tLocation =
        std::dynamic_pointer_cast<TopazLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(tLocation, std::invalid_argument,
                              "location must be a TopazLocation.");
    std::shared_ptr<TopazAccessInfo> tAi =
        std::dynamic_pointer_cast<TopazAccessInfo>(aiToWrite);

    size_t totaldatalen = data.size() + tLocation->byte_;
    int nbPages         = 0;
    size_t buflen       = 0;
    while (buflen < totaldatalen)
    {
        buflen += 8;
        nbPages++;
    }

    // The pages 13 to 15 hold reserved, lock and OTP bytes: only write them on purpose.
    const int lastPage = tLocation->page + nbPages - 1;
    EXCEPTION_ASSERT_WITH_LOG(tLocation->page > 12 || lastPage <= 12 ||
                                  !(behaviorFlags & CB_AUTOSWITCHAREA),
                              std::invalid_argument,
                              "The data would overwrite the lock bytes of the card.");

    EXCEPTION_ASSERT_WITH_LOG(!tAi || !tAi->lockPage ||
                                  (tLocation->page >= 1 && lastPage <= 12),
                              std::invalid_argument, "Only the pages 1 to 12 can be locked.");

    if (nbPages >= 1)
    {
        ByteVector dataPages;
        dataPages.resize(buflen, 0x00);
        // Keep the bytes around the data in the first and the last page.
        const auto keepPage = [&](int page) {
            const ByteVector current =
                getTopazChip()->getTopazCommands()->readPage(tLocation->page + page);
            EXCEPTION_ASSERT_WITH_LOG(current.size() == 8, CardException,
                                      "The card returned an incomplete page.");
            std::copy(current.begin(), current.end(), dataPages.begin() + page * 8);
        };
        if (tLocation->byte_ > 0)
            keepPage(0);
        if (totaldatalen < buflen && (nbPages > 1 || tLocation->byte_ == 0))
            keepPage(nbPages - 1);
        std::copy(data.begin(), data.end(), dataPages.begin() + tLocation->byte_);

        if (behaviorFlags & CB_AUTOSWITCHAREA)
        {
            getTopazChip()->getTopazCommands()->writePages(
                tLocation->page, tLocation->page + nbPages - 1, dataPages);
        }
        else
        {
            getTopazChip()->getTopazCommands()->writePage(tLocation->page, dataPages);
        }

        if (tAi && tAi->lockPage)
        {
            for (int i = tLocation->page; i < tLocation->page + nbPages; ++i)
            {
                getTopazChip()->getTopazCommands()->lockPage(i);
            }
        }
    }
}

ByteVector TopazStorageCardService::readData(std::shared_ptr<Location> location,
                                             std::shared_ptr<AccessInfo> /*aiToUse*/,
                                             size_t length, CardBehavior behaviorFlags)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");
    ByteVector ret;
    std::shared_ptr<TopazLocation> tLocation =
        std::dynamic_pointer_cast<TopazLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(tLocation, std::invalid_argument,
                              "location must be a TopazLocation.");

    size_t totaldatalen = length + tLocation->byte_;
    int nbPages         = 0;
    size_t buflen       = 0;
    while (buflen < totaldatalen)
    {
        buflen += 8;
        nbPages++;
    }

    if (nbPages >= 1)
    {
        ByteVector dataPages;

        if (behaviorFlags & CB_AUTOSWITCHAREA)
        {
            dataPages = getTopazChip()->getTopazCommands()->readPages(
                tLocation->page, tLocation->page + nbPages - 1);
        }
        else
        {
            dataPages = getTopazChip()->getTopazCommands()->readPage(tLocation->page);
        }

        EXCEPTION_ASSERT_WITH_LOG(dataPages.size() >= totaldatalen, CardException,
                                  "The card returned less data than expected.");
        ret.insert(ret.end(), dataPages.begin() + tLocation->byte_,
                   dataPages.begin() + tLocation->byte_ + length);
    }
    return ret;
}

ByteVector
    TopazStorageCardService::readDataHeader(std::shared_ptr<Location> /*location*/,
                                            std::shared_ptr<AccessInfo> /*aiToUse*/)
{
    return {};
}

void TopazStorageCardService::erase()
{
    ByteVector zeroblock(8, 0x00);
    const unsigned int nbBlocks = getTopazChip()->getNbBlocks(true);
    for (unsigned int i = 1; i < nbBlocks; ++i)
    {
        // Don't try to write on Reserved/Lock/OTP bytes
        if (i != 13 && i != 14 && i != 15)
        {
            getTopazChip()->getTopazCommands()->writePage(i, zeroblock);
        }
    }
}
}

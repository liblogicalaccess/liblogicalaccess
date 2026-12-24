/**
 * \file mifareultralighstoragecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Ultralight storage card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightstoragecardservice.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaccessinfo.hpp>

namespace logicalaccess
{
MifareUltralightStorageCardService::MifareUltralightStorageCardService(
    std::shared_ptr<Chip> chip)
    : StorageCardService(chip)
{
}

MifareUltralightStorageCardService::~MifareUltralightStorageCardService()
{
}

void MifareUltralightStorageCardService::erase(std::shared_ptr<Location> location,
                                               std::shared_ptr<AccessInfo> aiToUse)
{
    std::shared_ptr<MifareUltralightLocation> mLocation =
        std::dynamic_pointer_cast<MifareUltralightLocation>(location);
    if (!mLocation)
    {
        return;
    }

    ByteVector zeroblock(4, 0x00);

    writeData(location, aiToUse, std::shared_ptr<AccessInfo>(), zeroblock, CB_DEFAULT);
}

void MifareUltralightStorageCardService::writeData(
    std::shared_ptr<Location> location, std::shared_ptr<AccessInfo> aiToUse,
    std::shared_ptr<AccessInfo> aiToWrite, const ByteVector &data,
    CardBehavior behaviorFlags)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<MifareUltralightLocation> mLocation =
        std::dynamic_pointer_cast<MifareUltralightLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(mLocation, std::invalid_argument,
                              "location must be a MifareUltralightLocation.");
    std::shared_ptr<MifareUltralightAccessInfo> mAi =
        std::dynamic_pointer_cast<MifareUltralightAccessInfo>(aiToWrite);

    authenticate(aiToUse);

    size_t totaldatalen = data.size() + mLocation->byte_;
    int nbPages         = 0;
    size_t buflen       = 0;
    while (buflen < totaldatalen)
    {
        buflen += 4;
        nbPages++;
    }

    if (nbPages >= 1)
    {
        ByteVector dataPages;
        dataPages.resize(buflen, 0x00);

        // Pages are written as a whole: keep the bytes that are not part of the data.
        const auto cmd = getMifareUltralightChip()->getMifareUltralightCommands();
        const auto keepPage = [&](int index) {
            const ByteVector page = cmd->readPage(mLocation->page + index);
            EXCEPTION_ASSERT_WITH_LOG(page.size() >= 4, CardException,
                                      "Can't read the page to update.");
            copy(page.begin(), page.begin() + 4, dataPages.begin() + index * 4);
        };
        if (mLocation->byte_ != 0)
            keepPage(0);
        if (totaldatalen % 4 != 0 && (nbPages > 1 || mLocation->byte_ == 0))
            keepPage(nbPages - 1);
        copy(data.begin(), data.end(), dataPages.begin() + mLocation->byte_);

        if (mAi && mAi->lockPage)
        {
            // Throws if a page can't be locked, before anything is written.
            int lockBlock = 0;
            for (int i = mLocation->page; i < mLocation->page + nbPages; ++i)
                getMifareUltralightChip()->getLockBits(i, lockBlock);
        }

        if (behaviorFlags & CB_AUTOSWITCHAREA)
        {
            getMifareUltralightChip()->getMifareUltralightCommands()->writePages(
                mLocation->page, mLocation->page + nbPages - 1, dataPages);
        }
        else
        {
            getMifareUltralightChip()->getMifareUltralightCommands()->writePage(
                mLocation->page, dataPages);
        }

        if (mAi && mAi->lockPage)
        {
            for (int i = mLocation->page; i < mLocation->page + nbPages; ++i)
            {
                getMifareUltralightChip()->getMifareUltralightCommands()->lockPage(i);
            }
        }
    }

    changeAccess(aiToWrite);
}

void MifareUltralightStorageCardService::authenticate(
    std::shared_ptr<AccessInfo> /*aiToUse*/)
{
}

void MifareUltralightStorageCardService::changeAccess(
    std::shared_ptr<AccessInfo> /*aiToWrite*/)
{
}

ByteVector
MifareUltralightStorageCardService::readData(std::shared_ptr<Location> location,
                                             std::shared_ptr<AccessInfo> aiToUse,
                                             size_t length, CardBehavior behaviorFlags)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");
    ByteVector ret;
    std::shared_ptr<MifareUltralightLocation> mLocation =
        std::dynamic_pointer_cast<MifareUltralightLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(mLocation, std::invalid_argument,
                              "location must be a MifareLocation.");

    authenticate(aiToUse);

    size_t totaldatalen = length + mLocation->byte_;
    int nbPages         = 0;
    size_t buflen       = 0;
    while (buflen < totaldatalen)
    {
        buflen += 4;
        nbPages++;
    }

    if (nbPages >= 1)
    {
        ByteVector dataPages;

        if (behaviorFlags & CB_AUTOSWITCHAREA)
        {
            dataPages =
                getMifareUltralightChip()->getMifareUltralightCommands()->readPages(
                    mLocation->page, mLocation->page + nbPages - 1);
        }
        else
        {
            dataPages =
                getMifareUltralightChip()->getMifareUltralightCommands()->readPage(
                    mLocation->page);
        }

        EXCEPTION_ASSERT_WITH_LOG(dataPages.size() >= totaldatalen, CardException,
                                  "The card returned less data than expected.");
        ret.insert(ret.end(), dataPages.begin() + mLocation->byte_,
                   dataPages.begin() + mLocation->byte_ + length);
    }
    return ret;
}

ByteVector MifareUltralightStorageCardService::readDataHeader(
    std::shared_ptr<Location> /*location*/, std::shared_ptr<AccessInfo> /*aiToUse*/)
{
    return {};
}
}
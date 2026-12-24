/**
 * \file felicalitestoragecardservice.cpp
 * \brief FeliCa Lite and FeliCa Lite-S storage card service.
 */

#include <logicalaccess/plugins/cards/felica/felicalitestoragecardservice.hpp>

#include <algorithm>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/felica/felicaliteaccessinfo.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const size_t BLOCK_SIZE = 16;

/// Get the key of the access informations, or null if there is none.
std::shared_ptr<TripleDESKey> getKey(const std::shared_ptr<AccessInfo> &ai)
{
    if (!ai)
        return nullptr;
    const auto liteAi = std::dynamic_pointer_cast<FeliCaLiteAccessInfo>(ai);
    EXCEPTION_ASSERT_WITH_LOG(liteAi, std::invalid_argument,
                              "The access informations must be FeliCaLiteAccessInfo.");
    return liteAi->key && !liteAi->key->isEmpty() ? liteAi->key : nullptr;
}

std::vector<unsigned short> getBlocks(const std::shared_ptr<Location> &location,
                                      size_t length, CardBehavior behaviorFlags)
{
    const auto felicaLocation = std::dynamic_pointer_cast<FeliCaLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(felicaLocation, std::invalid_argument,
                              "location must be a FeliCaLocation.");
    const size_t count = (length + BLOCK_SIZE - 1) / BLOCK_SIZE;
    EXCEPTION_ASSERT_WITH_LOG(count <= 1 || (behaviorFlags & CB_AUTOSWITCHAREA),
                              std::invalid_argument, "The data don't fit in one block.");
    EXCEPTION_ASSERT_WITH_LOG(felicaLocation->block + count <= 15, std::invalid_argument,
                              "The card only has 15 blocks.");
    std::vector<unsigned short> blocks;
    for (size_t i = 0; i < count; ++i)
        blocks.push_back(static_cast<unsigned short>(felicaLocation->block + i));
    return blocks;
}
}

FeliCaLiteStorageCardService::FeliCaLiteStorageCardService(std::shared_ptr<Chip> chip)
    : FeliCaStorageCardService(chip)
{
}

std::shared_ptr<FeliCaLiteCommands> FeliCaLiteStorageCardService::getLite() const
{
    const auto chip = std::dynamic_pointer_cast<FeliCaLiteChip>(getChip());
    EXCEPTION_ASSERT_WITH_LOG(chip, std::invalid_argument, "The chip must be a FeliCa Lite.");
    return chip->getFeliCaLiteCommands();
}

void FeliCaLiteStorageCardService::authenticate(const std::shared_ptr<TripleDESKey> &key,
                                                const std::vector<unsigned short> &blocks,
                                                bool write)
{
    const auto lite = getLite();
    lite->authenticateCard(key);

    // Only when needed: each authentication of the reader wears the card.
    const auto configuration = lite->readConfiguration();
    const uint16_t mask =
        write ? configuration.writeAuthentication : configuration.readAuthentication;
    if (std::any_of(blocks.begin(), blocks.end(),
                    [&](unsigned short block) { return (mask >> block) & 1; }))
        lite->authenticateReader();
}

void FeliCaLiteStorageCardService::writeData(std::shared_ptr<Location> location,
                                             std::shared_ptr<AccessInfo> aiToUse,
                                             std::shared_ptr<AccessInfo> aiToWrite,
                                             const ByteVector &data,
                                             CardBehavior behaviorFlags)
{
    const auto key    = getKey(aiToUse);
    const auto newKey = getKey(aiToWrite);
    if (!key)
    {
        FeliCaStorageCardService::writeData(location, nullptr, nullptr, data, behaviorFlags);
    }
    else
    {
        const auto blocks = getBlocks(location, data.size(), behaviorFlags);
        const auto lite   = getLite();
        authenticate(key, blocks, true);

        ByteVector blocksData = data;
        blocksData.resize(blocks.size() * BLOCK_SIZE, 0x00);
        const bool isLiteS = std::dynamic_pointer_cast<FeliCaLiteChip>(getChip())->isLiteS();
        for (size_t i = 0; i < blocks.size(); ++i)
        {
            const auto begin = blocksData.begin() + i * BLOCK_SIZE;
            const ByteVector block(begin, begin + BLOCK_SIZE);
            if (isLiteS)
            {
                lite->writeWithMac(blocks[i], block);
                continue;
            }
            // A FeliCa Lite can't check what it receives: read it again.
            getFeliCaChip()->getFeliCaCommands()->write(FELICA_CODE_NDEF_WRITE, blocks[i],
                                                        block);
            EXCEPTION_ASSERT_WITH_LOG(lite->readWithMac({blocks[i]}) == block, CardException,
                                      "The card didn't write the data.");
        }
    }

    if (newKey)
        getLite()->changeKey(newKey);
}

ByteVector FeliCaLiteStorageCardService::readData(std::shared_ptr<Location> location,
                                                  std::shared_ptr<AccessInfo> aiToUse,
                                                  size_t length, CardBehavior behaviorFlags)
{
    const auto key = getKey(aiToUse);
    if (!key)
        return FeliCaStorageCardService::readData(location, nullptr, length, behaviorFlags);

    const auto blocks = getBlocks(location, length, behaviorFlags);
    authenticate(key, blocks, false);

    ByteVector data;
    for (size_t i = 0; i < blocks.size(); i += 3)
    {
        const size_t end      = (std::min)(i + 3, blocks.size());
        const ByteVector part = getLite()->readWithMac(
            std::vector<unsigned short>(blocks.begin() + i, blocks.begin() + end));
        data.insert(data.end(), part.begin(), part.end());
    }
    data.resize(length);
    return data;
}
}

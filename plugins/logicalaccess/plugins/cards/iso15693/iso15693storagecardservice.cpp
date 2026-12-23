/**
 * \file iso15693storagecardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ISO15693 storage card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693storagecardservice.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693location.hpp>
#include <logicalaccess/cards/locationnode.hpp>

namespace logicalaccess
{
ISO15693StorageCardService::ISO15693StorageCardService(std::shared_ptr<Chip> chip)
    : StorageCardService(chip)
{
}

ISO15693StorageCardService::~ISO15693StorageCardService()
{
}

std::shared_ptr<ISO15693Commands> ISO15693StorageCardService::getCommands() const
{
    auto commands = getISO15693Chip()->getISO15693Commands();
    EXCEPTION_ASSERT_WITH_LOG(commands, CardException,
                              "ISO 15693 commands not implemented on this reader.");
    return commands;
}

size_t ISO15693StorageCardService::getFirstBlock(std::shared_ptr<Location> location)
{
    EXCEPTION_ASSERT_WITH_LOG(location, std::invalid_argument,
                              "location cannot be null.");

    std::shared_ptr<ISO15693Location> icLocation =
        std::dynamic_pointer_cast<ISO15693Location>(location);

    EXCEPTION_ASSERT_WITH_LOG(icLocation, std::invalid_argument,
                              "location must be a ISO15693Location.");
    EXCEPTION_ASSERT_WITH_LOG(icLocation->block >= 0, std::invalid_argument,
                              "The location must be a block.");
    return static_cast<size_t>(icLocation->block);
}

size_t ISO15693StorageCardService::getBlockSize(size_t block)
{
    if (blockSize_ == 0)
    {
        const auto sysinfo = getCommands()->getSystemInformation();
        size_t size        = 0;
        if (sysinfo.hasVICCMemorySize)
            size = static_cast<size_t>(sysinfo.blockSize);
        else
            size = getCommands()->readBlock(block).size();

        // Some readers answer with all the blocks until the end of the card.
        EXCEPTION_ASSERT_WITH_LOG(size >= 1 && size <= 32, CardException,
                                  "The size of the blocks of the card is unknown.");
        blockSize_ = size;
    }
    return blockSize_;
}

ByteVector ISO15693StorageCardService::readBlock(size_t block, size_t blockSize)
{
    const ByteVector data = getCommands()->readBlock(block, blockSize);
    EXCEPTION_ASSERT_WITH_LOG(data.size() == blockSize, CardException,
                              "The block has not been read entirely.");
    return data;
}

void ISO15693StorageCardService::erase(std::shared_ptr<Location> location,
                                       std::shared_ptr<AccessInfo> aiToUse)
{
    const ByteVector zeros(getBlockSize(getFirstBlock(location)), 0x00);
    writeData(location, aiToUse, nullptr, zeros, CB_DEFAULT);
}

void ISO15693StorageCardService::writeData(std::shared_ptr<Location> location,
                                           std::shared_ptr<AccessInfo>,
                                           std::shared_ptr<AccessInfo>,
                                           const ByteVector &data, CardBehavior)
{
    const size_t first = getFirstBlock(location);
    if (data.empty())
        return;

    const size_t blockSize = getBlockSize(first);
    const size_t nbBlocks  = (data.size() + blockSize - 1) / blockSize;

    // Read the last block before writing anything: it fails if the data doesn't fit in the
    // card, and gives the bytes to keep at the end of the block.
    ByteVector blocks = data;
    if (nbBlocks > 1 || data.size() < blockSize)
    {
        const ByteVector last = readBlock(first + nbBlocks - 1, blockSize);
        const size_t used     = data.size() - (nbBlocks - 1) * blockSize;
        blocks.insert(blocks.end(), last.begin() + static_cast<std::ptrdiff_t>(used),
                      last.end());
    }

    for (size_t i = 0; i < nbBlocks; ++i)
    {
        const auto begin = blocks.begin() + static_cast<std::ptrdiff_t>(i * blockSize);
        getCommands()->writeBlock(
            first + i, ByteVector(begin, begin + static_cast<std::ptrdiff_t>(blockSize)));
    }
}

ByteVector ISO15693StorageCardService::readData(std::shared_ptr<Location> location,
                                                std::shared_ptr<AccessInfo>,
                                                size_t length, CardBehavior)
{
    const size_t first     = getFirstBlock(location);
    const size_t blockSize = getBlockSize(first);

    ByteVector data;
    for (size_t block = first; data.size() < length; ++block)
    {
        const ByteVector read = readBlock(block, blockSize);
        data.insert(data.end(), read.begin(), read.end());
    }
    data.resize(length);
    return data;
}

ByteVector
    ISO15693StorageCardService::readDataHeader(std::shared_ptr<Location> /*location*/,
                                               std::shared_ptr<AccessInfo> /*aiToUse*/)
{
    return {};
}
}
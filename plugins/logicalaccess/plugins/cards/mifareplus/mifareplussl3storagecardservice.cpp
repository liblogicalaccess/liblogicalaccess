/**
 * \file mifareplussl3storagecardservice.cpp
 * \brief Storage service for a MifarePlus in security level 3.
 */

#include <logicalaccess/plugins/cards/mifareplus/mifareplussl3storagecardservice.hpp>

#include <algorithm>
#include <vector>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL3Chip.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const size_t BLOCK_SIZE = 16;

/// The offset of the access bits in the sector trailer. The general purpose byte follows.
const size_t ACCESS_BITS_OFFSET = 6;

enum class Operation
{
    ReadData,
    WriteData,
    ReadTrailer,
    WriteTrailer,
    WriteKeys
};

/// A part of a data block.
struct Chunk
{
    int sector;
    int block;
    size_t offset;
    size_t length;
};

struct AllowedKeys
{
    bool a;
    bool b;
};

/// The keys the access conditions accept for an operation. The block is only used for data.
AllowedKeys allowedKeys(const MifareAccessInfo::SectorAccessBits &sab, int sector,
                        int block, Operation operation)
{
    if (operation == Operation::ReadData || operation == Operation::WriteData)
    {
        // The blocks of a 16 block sector share the conditions by groups of five.
        const auto &bits = sab.d_data_blocks_access_bits[sector >= 32 ? block / 5 : block];
        const int condition = (bits.c1 << 2) | (bits.c2 << 1) | static_cast<int>(bits.c3);
        if (operation == Operation::ReadData)
        {
            const bool onlyB = condition == 3 || condition == 5;
            return {!onlyB && condition != 7, condition != 7};
        }
        return {condition == 0,
                condition == 0 || condition == 3 || condition == 4 || condition == 6};
    }

    const auto &bits    = sab.d_sector_trailer_access_bits;
    const int condition = (bits.c1 << 2) | (bits.c2 << 1) | static_cast<int>(bits.c3);
    switch (operation)
    {
    case Operation::ReadTrailer: return {true, condition >= 3};
    case Operation::WriteTrailer:
        return {condition == 1, condition == 3 || condition == 5};
    default: // the keys
        return {condition == 0 || condition == 1, condition == 3 || condition == 4};
    }
}

/// The key to use for an operation. Throws when the access informations have none.
MifareKeyType selectKey(const MifarePlusSL3AccessInfo &ai, int sector, int block,
                        Operation operation)
{
    const AllowedKeys allowed = allowedKeys(ai.sab, sector, block, operation);
    if (allowed.a && ai.keyA && !ai.keyA->isEmpty())
        return KT_KEY_A;
    if (allowed.b && ai.keyB && !ai.keyB->isEmpty())
        return KT_KEY_B;
    THROW_EXCEPTION_WITH_LOG(CardException,
                             "The access conditions do not allow this operation with the "
                             "given keys.");
}

void authenticate(MifarePlusSL3Commands_NEW &commands, const MifarePlusSL3AccessInfo &ai,
                  int sector, MifareKeyType type)
{
    EXCEPTION_ASSERT_WITH_LOG(
        commands.authenticate(sector, type == KT_KEY_A ? ai.keyA : ai.keyB, type),
        CardException, "MifarePlus authentication failed.");
}

uint16_t cardBlock(int sector, int block)
{
    return static_cast<uint16_t>(MifareCommands::getSectorStartBlock(sector) + block);
}

/**
 * Every write has its own session: the encryption then only depends on counters which are
 * zero. The card does not notice wrongly encrypted data (the MAC is computed on what is
 * sent), it would store garbage, possibly as a key.
 */
void writeBlock(MifarePlusSL3Commands_NEW &commands, const MifarePlusSL3AccessInfo &ai,
                int sector, int block, Operation operation, const ByteVector &data)
{
    authenticate(commands, ai, sector, selectKey(ai, sector, block, operation));
    commands.writeBlock(cardBlock(sector, block), data);
}

ByteVector readTrailer(MifarePlusSL3Commands_NEW &commands,
                       const MifarePlusSL3AccessInfo &ai, int sector)
{
    authenticate(commands, ai, sector, selectKey(ai, sector, 0, Operation::ReadTrailer));
    return commands.readBlocks(cardBlock(sector, MifareCommands::getNbBlocks(sector)), 1);
}

void writeAccessInfo(MifarePlusSL3Commands_NEW &commands, MifarePlusSL3AccessInfo current,
                     const MifarePlusSL3AccessInfo &wanted, int sector)
{
    // The conditions in force are the ones of the card, not the ones the caller expects.
    ByteVector trailer = readTrailer(commands, current, sector);
    EXCEPTION_ASSERT_WITH_LOG(
        current.sab.fromArray(ByteVector(trailer.begin() + ACCESS_BITS_OFFSET,
                                         trailer.begin() + ACCESS_BITS_OFFSET + 3)),
        CardException, "The access bits of the sector are not valid.");

    // Only the access bits and the general purpose byte change. The byte before them
    // tells whether plain communication is allowed.
    ByteVector newTrailer     = trailer;
    const ByteVector newBits  = wanted.sab.toArray();
    std::copy(newBits.begin(), newBits.end(), newTrailer.begin() + ACCESS_BITS_OFFSET);
    newTrailer[ACCESS_BITS_OFFSET + 3] = wanted.gpb;

    // Refuse before the first change rather than between two of them.
    selectKey(current, sector, 0, Operation::WriteKeys);
    if (newTrailer != trailer)
        selectKey(current, sector, 0, Operation::WriteTrailer);

    for (const MifareKeyType type : {KT_KEY_A, KT_KEY_B})
    {
        const auto &newKey = type == KT_KEY_A ? wanted.keyA : wanted.keyB;
        if (!newKey || newKey->isEmpty())
            continue;
        authenticate(commands, current, sector,
                     selectKey(current, sector, 0, Operation::WriteKeys));
        commands.changeKey(sector, type, newKey);
        // The next authentication needs the new key.
        (type == KT_KEY_A ? current.keyA : current.keyB) = newKey;
    }

    // Last, as the new conditions may forbid to change the keys.
    if (newTrailer != trailer)
        writeBlock(commands, current, sector, MifareCommands::getNbBlocks(sector),
                   Operation::WriteTrailer, newTrailer);
}

std::shared_ptr<MifarePlusSL3AccessInfo> toAccessInfo(std::shared_ptr<AccessInfo> ai)
{
    if (!ai)
        return std::make_shared<MifarePlusSL3AccessInfo>();
    auto sl3 = std::dynamic_pointer_cast<MifarePlusSL3AccessInfo>(ai);
    EXCEPTION_ASSERT_WITH_LOG(sl3, std::invalid_argument,
                              "The access informations must be a MifarePlusSL3AccessInfo.");
    return sl3;
}

std::shared_ptr<MifarePlusSL3Chip> toChip(const std::shared_ptr<Chip> &chip)
{
    auto sl3 = std::dynamic_pointer_cast<MifarePlusSL3Chip>(chip);
    EXCEPTION_ASSERT_WITH_LOG(sl3, std::invalid_argument,
                              "The chip must be a MifarePlusSL3Chip.");
    return sl3;
}

std::shared_ptr<MifarePlusSL3Commands_NEW> toCommands(const std::shared_ptr<Chip> &chip)
{
    auto commands =
        std::dynamic_pointer_cast<MifarePlusSL3Commands_NEW>(chip->getCommands());
    EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                              "The chip has no MifarePlus SL3 commands.");
    return commands;
}

/// The location, checked. A block of -1 is the first one of the sector.
MifareLocation toLocation(const std::shared_ptr<Location> &location, int nbSectors)
{
    auto mifare = std::dynamic_pointer_cast<MifareLocation>(location);
    EXCEPTION_ASSERT_WITH_LOG(mifare, std::invalid_argument,
                              "location must be a MifareLocation.");
    EXCEPTION_ASSERT_WITH_LOG(!mifare->useMAD, LibLogicalAccessException,
                              "The MAD is not supported in security level 3.");

    MifareLocation result = *mifare;
    if (result.block == -1)
        result.block = 0;
    EXCEPTION_ASSERT_WITH_LOG(result.sector >= 0 && result.sector < nbSectors,
                              std::invalid_argument, "The sector does not exist.");
    EXCEPTION_ASSERT_WITH_LOG(result.block >= 0 && result.block < MifareCommands::getNbBlocks(
                                                                      result.sector),
                              std::invalid_argument, "The location is not a data block.");
    EXCEPTION_ASSERT_WITH_LOG(result.byte_ >= 0 &&
                                  result.byte_ < static_cast<int>(BLOCK_SIZE),
                              std::invalid_argument, "The byte offset is not valid.");
    return result;
}

/// Splits a range of bytes by block. Sector trailers are skipped.
std::vector<Chunk> split(const MifareLocation &location, size_t length, int nbSectors,
                         CardBehavior behaviorFlags)
{
    std::vector<Chunk> chunks;
    int sector    = location.sector;
    int block     = location.block;
    size_t offset = static_cast<size_t>(location.byte_);
    while (length > 0)
    {
        if (block == MifareCommands::getNbBlocks(sector))
        {
            ++sector;
            block = 0;
            EXCEPTION_ASSERT_WITH_LOG((behaviorFlags & CB_AUTOSWITCHAREA) &&
                                          sector < nbSectors,
                                      std::invalid_argument,
                                      "The data does not fit into the area.");
        }
        // Parentheses: windows.h defines a min macro.
        const size_t part = (std::min)(length, BLOCK_SIZE - offset);
        chunks.push_back({sector, block, offset, part});
        length -= part;
        offset = 0;
        ++block;
    }
    return chunks;
}
}

MifarePlusSL3StorageCardService::MifarePlusSL3StorageCardService(std::shared_ptr<Chip> chip)
    : StorageCardService(chip)
{
}

void MifarePlusSL3StorageCardService::erase(std::shared_ptr<Location> location,
                                            std::shared_ptr<AccessInfo> aiToUse)
{
    auto start = std::make_shared<MifareLocation>(
        toLocation(location, toChip(getChip())->getNbSectors()));
    start->byte_ = 0;
    if (start->sector == 0 && start->block == 0)
        start->block = 1; // the manufacturer block

    const size_t blocks = MifareCommands::getNbBlocks(start->sector) - start->block;
    writeData(start, aiToUse, nullptr, ByteVector(blocks * BLOCK_SIZE, 0x00), CB_DEFAULT);
}

void MifarePlusSL3StorageCardService::writeData(std::shared_ptr<Location> location,
                                                std::shared_ptr<AccessInfo> aiToUse,
                                                std::shared_ptr<AccessInfo> aiToWrite,
                                                const ByteVector &data,
                                                CardBehavior behaviorFlags)
{
    const int nbSectors = toChip(getChip())->getNbSectors();
    const auto commands = toCommands(getChip());
    const auto ai       = toAccessInfo(aiToUse);
    const auto newAi    = aiToWrite ? toAccessInfo(aiToWrite) : nullptr;
    const auto start    = toLocation(location, nbSectors);
    const auto chunks   = split(start, data.size(), nbSectors, behaviorFlags);

    // Check everything before the first write.
    EXCEPTION_ASSERT_WITH_LOG(start.sector != 0 || start.block != 0, std::invalid_argument,
                              "The manufacturer block cannot be written.");
    for (const Chunk &chunk : chunks)
        selectKey(*ai, chunk.sector, chunk.block, Operation::WriteData);

    size_t position = 0;
    for (const Chunk &chunk : chunks)
    {
        ByteVector block(BLOCK_SIZE, 0x00);
        if (chunk.length != BLOCK_SIZE)
        {
            authenticate(*commands, *ai, chunk.sector,
                         selectKey(*ai, chunk.sector, chunk.block, Operation::ReadData));
            block = commands->readBlocks(cardBlock(chunk.sector, chunk.block), 1);
        }
        std::copy(data.begin() + position, data.begin() + position + chunk.length,
                  block.begin() + chunk.offset);
        writeBlock(*commands, *ai, chunk.sector, chunk.block, Operation::WriteData, block);
        position += chunk.length;
    }

    const bool hasNewKey = newAi && ((newAi->keyA && !newAi->keyA->isEmpty()) ||
                                     (newAi->keyB && !newAi->keyB->isEmpty()));
    if (hasNewKey)
    {
        const int lastSector = chunks.empty() ? start.sector : chunks.back().sector;
        for (int sector = start.sector; sector <= lastSector; ++sector)
            writeAccessInfo(*commands, *ai, *newAi, sector);
    }
}

ByteVector MifarePlusSL3StorageCardService::readData(std::shared_ptr<Location> location,
                                                     std::shared_ptr<AccessInfo> aiToUse,
                                                     size_t length,
                                                     CardBehavior behaviorFlags)
{
    const int nbSectors = toChip(getChip())->getNbSectors();
    const auto commands = toCommands(getChip());
    const auto ai       = toAccessInfo(aiToUse);
    const auto chunks =
        split(toLocation(location, nbSectors), length, nbSectors, behaviorFlags);

    ByteVector result;
    int sector         = -1;
    MifareKeyType type = KT_KEY_A;
    for (const Chunk &chunk : chunks)
    {
        const MifareKeyType wanted =
            selectKey(*ai, chunk.sector, chunk.block, Operation::ReadData);
        if (chunk.sector != sector || wanted != type)
        {
            authenticate(*commands, *ai, chunk.sector, wanted);
            sector = chunk.sector;
            type   = wanted;
        }
        const ByteVector block =
            commands->readBlocks(cardBlock(chunk.sector, chunk.block), 1);
        result.insert(result.end(), block.begin() + chunk.offset,
                      block.begin() + chunk.offset + chunk.length);
    }
    return result;
}

ByteVector
MifarePlusSL3StorageCardService::readDataHeader(std::shared_ptr<Location> location,
                                                std::shared_ptr<AccessInfo> aiToUse)
{
    const auto start = toLocation(location, toChip(getChip())->getNbSectors());
    return readTrailer(*toCommands(getChip()), *toAccessInfo(aiToUse), start.sector);
}
}

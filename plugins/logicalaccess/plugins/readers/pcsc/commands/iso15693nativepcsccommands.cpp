/**
 * \file iso15693nativepcsccommands.cpp
 * \brief ISO 15693 commands for PC/SC readers that pass the card's own commands.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/iso15693nativepcsccommands.hpp>

#include <algorithm>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
const unsigned char MANUFACTURER_INFINEON = 0x05;
const unsigned char MANUFACTURER_TI       = 0x07;

const unsigned char MANUFACTURER_ST       = 0x02;

/// The extended commands have block numbers of 2 bytes, least significant byte first.
bool needsExtendedCommand(size_t block)
{
    EXCEPTION_ASSERT_WITH_LOG(block <= 0xffff, std::invalid_argument,
                              "The block number is too high.");
    return block > 0xff;
}

ByteVector blockAddress(size_t block)
{
    if (needsExtendedCommand(block))
        return {static_cast<unsigned char>(block), static_cast<unsigned char>(block >> 8)};
    return {static_cast<unsigned char>(block)};
}

/**
 * \brief Get the number of blocks (of 4 bytes) of the chips that don't support the Get
 * System Information command, 0 for the other ones.
 */
int nbBlocksFromUID(const ByteVector &uid)
{
    const unsigned char chip = uid[5];
    if (uid[6] == MANUFACTURER_INFINEON)
    {
        // my-d vicinity datasheets (SRF 55VxxP and SRF 55VxxS), UID coding
        if (chip == 0x40 || chip == 0x50)
            return 56;
        if (chip == 0x00 || chip == 0x10)
            return 248;
    }
    // Tag-it HF-I Standard and Pro
    if (uid[6] == MANUFACTURER_TI && ((chip & 0xFE) == 0xC0 || (chip & 0xFE) == 0xC4))
        return 8;
    return 0;
}
}

ISO15693NativePCSCCommands::ISO15693NativePCSCCommands(std::string ct)
    : ISO15693PCSCCommands(ct)
{
}

ByteVector ISO15693NativePCSCCommands::getUID()
{
    ByteVector uid = getPCSCReaderCardAdapter()
                         ->sendAPDUCommand(0xFF, 0xCA, 0x00, 0x00, 0x00)
                         .getData();
    // The order depends on the reader.
    if (uid.size() == 8 && uid.back() != 0xE0)
        std::reverse(uid.begin(), uid.end());
    EXCEPTION_ASSERT_WITH_LOG(uid.size() == 8 && uid.back() == 0xE0, CardException,
                              "The identifier isn't the one of an ISO 15693 card.");
    return uid;
}

ByteVector ISO15693NativePCSCCommands::exchange(const ByteVector &uid,
                                                unsigned char command,
                                                const ByteVector &parameters, bool option)
{
    // Addressed command, high data rate
    ByteVector frame = {static_cast<unsigned char>(option ? 0x62 : 0x22), command};
    frame.insert(frame.end(), uid.begin(), uid.end());
    frame.insert(frame.end(), parameters.begin(), parameters.end());
    return exchangeFrame(frame);
}

ByteVector ISO15693NativePCSCCommands::sendCustomCommand(unsigned char command,
                                                         unsigned char manufacturer,
                                                         const ByteVector &parameters,
                                                         bool option, bool addressed)
{
    EXCEPTION_ASSERT_WITH_LOG(command >= 0xA0 && command <= 0xDF, std::invalid_argument,
                              "This isn't the code of a custom command.");

    ByteVector uid;
    if (addressed)
    {
        uid = getUID();
        EXCEPTION_ASSERT_WITH_LOG(uid[6] == manufacturer, CardException,
                                  "The card is from another manufacturer.");
    }
    // High data rate, addressed flag, option flag
    const int flags  = 0x02 | (addressed ? 0x20 : 0x00) | (option ? 0x40 : 0x00);
    ByteVector frame = {static_cast<unsigned char>(flags), command, manufacturer};
    frame.insert(frame.end(), uid.begin(), uid.end());
    frame.insert(frame.end(), parameters.begin(), parameters.end());
    return exchangeFrame(frame);
}

ByteVector ISO15693NativePCSCCommands::exchangeFrame(const ByteVector &frame)
{
    const ISO7816Response response = sendFrame(frame);
    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                              CardException, "The reader refused the command.");

    // An error is always the flags with the first bit set, and the error code.
    const ByteVector &data = response.getData();
    if (data.size() == 2 && data[0] == 0x01)
    {
        const bool locked = data[1] == 0x11 || data[1] == 0x12;
        THROW_EXCEPTION_WITH_LOG(
            CardException,
            (locked ? "The block or field is locked: error "
                    : "The card refused the command: error ") +
                BufferHelper::getHex(ByteVector{data[1]}),
            locked ? CardException::SECURITY_STATUS : CardException::DEFAULT);
    }
    return data;
}

void ISO15693NativePCSCCommands::change(unsigned char command, const ByteVector &parameters)
{
    const ByteVector uid = getUID();
    // The TI chips only answer to these commands with the option flag (Tag-it HF-I
    // reference guides, table 1-1). The iCode ones refuse it.
    exchange(uid, command, parameters, uid[6] == MANUFACTURER_TI);
}

void ISO15693NativePCSCCommands::stayQuiet()
{
    exchange(getUID(), 0x02);
}

void ISO15693NativePCSCCommands::lockBlock(size_t block)
{
    change(needsExtendedCommand(block) ? 0x32 : 0x22, blockAddress(block));
}

void ISO15693NativePCSCCommands::writeAFI(size_t afi)
{
    change(0x27, {static_cast<unsigned char>(afi)});
}

void ISO15693NativePCSCCommands::lockAFI()
{
    change(0x28);
}

void ISO15693NativePCSCCommands::writeDSFID(size_t dsfid)
{
    change(0x29, {static_cast<unsigned char>(dsfid)});
}

void ISO15693NativePCSCCommands::lockDSFID()
{
    change(0x2A);
}

ISO15693Commands::SystemInformation ISO15693NativePCSCCommands::getSystemInformation()
{
    SystemInformation info = {};
    const ByteVector uid   = getUID();

    info.nbBlocks = nbBlocksFromUID(uid);
    if (info.nbBlocks != 0)
    {
        info.hasVICCMemorySize = true;
        info.blockSize         = 4;
        return info;
    }

    ByteVector data;
    try
    {
        data = exchange(uid, 0x2B);
    }
    catch (const LibLogicalAccessException &)
    {
        LOG(LogLevel::INFOS) << "The card doesn't give its system information.";
        return info;
    }

    // [flags], information flags, UID, then the fields the information flags announce
    const auto found = std::search(data.begin(), data.end(), uid.begin(), uid.end());
    if (found == data.begin() || found == data.end())
        return info;
    const unsigned char fields = *(found - 1);
    auto next                  = found + static_cast<std::ptrdiff_t>(uid.size());
    const auto has             = [&](unsigned char field, std::ptrdiff_t size) {
        return (fields & field) != 0 && data.end() - next >= size;
    };

    if ((info.hasDSFID = has(0x01, 1)))
        info.DSFID = *next++;
    if ((info.hasAFI = has(0x02, 1)))
        info.AFI = *next++;
    if ((info.hasVICCMemorySize = has(0x04, 2)))
    {
        info.nbBlocks  = *next++ + 1;
        info.blockSize = (*next++ & 0x1f) + 1;
    }
    if ((info.hasICReference = has(0x08, 1)))
        info.ICReference = *next++;
    if (!info.hasVICCMemorySize)
        readExtendedMemorySize(uid, info);
    return info;
}

void ISO15693NativePCSCCommands::readExtendedMemorySize(const ByteVector &uid,
                                                        SystemInformation &info)
{
    // The cards with more than 256 blocks don't give their size in the usual command.
    // Extended Get System Information: memory size only, 2-byte addressing. The parameter is
    // before the identifier.
    ByteVector extended = {0x22, 0x3B, 0x14};
    extended.insert(extended.end(), uid.begin(), uid.end());
    std::vector<ByteVector> frames = {extended};
    if (uid[6] == MANUFACTURER_ST)
    {
        // M24LR16E-R and M24LR64E-R: Get System Information with the protocol extension flag
        ByteVector frame = {0x2A, 0x2B};
        frame.insert(frame.end(), uid.begin(), uid.end());
        frames.push_back(frame);
    }

    for (const auto &frame : frames)
    {
        ByteVector data;
        try
        {
            data = exchangeFrame(frame);
        }
        catch (const LibLogicalAccessException &)
        {
            continue;
        }
        const auto found = std::search(data.begin(), data.end(), uid.begin(), uid.end());
        if (found == data.begin() || found == data.end())
            continue;
        const unsigned char fields = *(found - 1);
        const std::ptrdiff_t skipped =
            static_cast<std::ptrdiff_t>(uid.size()) + (fields & 0x01) + ((fields >> 1) & 0x01);
        if ((fields & 0x04) == 0 || data.end() - found < skipped + 3)
            continue;
        const auto size        = found + skipped;
        info.hasVICCMemorySize = true;
        info.nbBlocks          = (size[0] | (size[1] << 8)) + 1;
        info.blockSize         = (size[2] & 0x1f) + 1;
        return;
    }
}

unsigned char ISO15693NativePCSCCommands::getSecurityStatus(size_t block)
{
    // Get Multiple Block Security Status: the number of blocks is minus one.
    ByteVector parameters = blockAddress(block);
    parameters.resize(2 * parameters.size(), 0x00);
    const ByteVector data =
        exchange(getUID(), needsExtendedCommand(block) ? 0x3C : 0x2C, parameters);
    EXCEPTION_ASSERT_WITH_LOG(!data.empty(), CardException,
                              "The answer of the reader is too short.");
    return data.back();
}
}

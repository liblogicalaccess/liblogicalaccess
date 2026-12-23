/**
 * \file cps3iso7816commands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/cps3iso7816commands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>

namespace logicalaccess
{
CPS3ISO7816Commands::CPS3ISO7816Commands()
    : ISO7816ISO7816Commands(CMD_CPS3ISO7816)
{
}

CPS3ISO7816Commands::CPS3ISO7816Commands(std::string ct)
    : ISO7816ISO7816Commands(ct)
{
}

ByteVector CPS3ISO7816Commands::readFile(unsigned short directory, unsigned short fileid,
                                         size_t offset, size_t length)
{
    const size_t maxLength = 0xE7; // Limit of the IAS-ECC cards
    const size_t maxOffset = 0x7FFF;

    ISO7816Commands::selectFile(static_cast<unsigned short>(CPS3_DF_MASTER));
    if (directory != CPS3_DF_MASTER)
        ISO7816Commands::selectFile(directory);

    const size_t size = selectElementaryFile(fileid);
    EXCEPTION_ASSERT_WITH_LOG(offset <= size && length <= size - offset, std::invalid_argument,
                              "Cannot read after the end of the file.");
    const size_t end = length > 0 ? offset + length : size;

    ByteVector data;
    while (offset < end)
    {
        EXCEPTION_ASSERT_WITH_LOG(offset <= maxOffset, LibLogicalAccessException,
                                  "The file is too long to be read.");
        const ByteVector part = readBinary((std::min)(maxLength, end - offset), offset);
        EXCEPTION_ASSERT_WITH_LOG(!part.empty(), LibLogicalAccessException,
                                  "The file is shorter than expected.");
        data.insert(data.end(), part.begin(), part.end());
        offset += part.size();
    }
    return data;
}

size_t CPS3ISO7816Commands::selectElementaryFile(unsigned short fileid)
{
    const ByteVector id = {static_cast<unsigned char>(fileid >> 8),
                           static_cast<unsigned char>(fileid & 0xff)};
    const ByteVector response = getWholeData(getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_SELECT_FILE, P1_SELECT_EF_UNDER_CURRENT_DF,
        P2_RETURN_FCP, static_cast<unsigned char>(id.size()), id, 0x00));

    // File control parameters (62), or the whole control information (6F) for some cards.
    const auto control = TLV::parse_tlvs(response);
    EXCEPTION_ASSERT_WITH_LOG(
        !control.empty() && (control[0]->tag() == 0x62 || control[0]->tag() == 0x6F),
        LibLogicalAccessException, "The card didn't describe the selected file.");

    size_t size = 0;
    for (const auto byte : TLV::get_child(TLV::parse_tlvs(control[0]->value()), 0x80)->value())
        size = (size << 8) | byte;
    return size;
}
}

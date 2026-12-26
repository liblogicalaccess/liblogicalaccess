/**
 * \file ntag424dnaiso7816commands.cpp
 * \brief Commands of the NTAG 424 DNA and NTAG 424 DNA TagTamper.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/ntag424dnaiso7816commands.hpp>

#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
constexpr unsigned char INS_GET_TT_STATUS = 0xF7;

TagTamperState toTagTamperState(unsigned char value)
{
    const auto state = static_cast<TagTamperState>(value);
    EXCEPTION_ASSERT_WITH_LOG(state == TagTamperState::Closed || state == TagTamperState::Opened ||
                                  state == TagTamperState::Invalid,
                              LibLogicalAccessException, "Unknown TagTamper state.");
    return state;
}
}

NTAG424DNAISO7816Commands::NTAG424DNAISO7816Commands()
    : NTAGDNAISO7816Commands(CMD_NTAG424DNAISO7816)
{
}

ByteVector NTAG424DNAISO7816Commands::getFileIDs()
{
    return {NTAGDNA_CC_FILE, NTAGDNA_NDEF_FILE, NTAGDNA_PROPRIETARY_FILE};
}

TagTamperStatus NTAG424DNAISO7816Commands::getTagTamperStatus()
{
    const ByteVector data = transmitProtected(INS_GET_TT_STATUS, {}, {});
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 2, LibLogicalAccessException,
                              "Invalid response for GetTTStatus.");
    return {toTagTamperState(data[0]), toTagTamperState(data[1])};
}
}

/**
 * \file ntagdnaiso7816commands.cpp
 * \brief Commands common to the NTAG DNA tags.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/ntagdnaiso7816commands.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3commands.hpp>

namespace logicalaccess
{
NTAGDNAISO7816Commands::NTAGDNAISO7816Commands(const std::string &cmd_type)
    : DESFireFixedAppISO7816Commands(cmd_type)
{
}

void NTAGDNAISO7816Commands::changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                                                const DESFireAccessRights &accessRights,
                                                const SDMConfiguration &sdm)
{
    constexpr unsigned char FILE_OPTION_SDM = 0x40;

    ByteVector settings = {static_cast<unsigned char>(comSettings | FILE_OPTION_SDM)};
    BufferHelper::setUShort(settings, AccessRightsInMemory(accessRights));
    const ByteVector sdmSettings = sdm.encode();
    settings.insert(settings.end(), sdmSettings.begin(), sdmSettings.end());

    transmitProtected(DF_INS_CHANGE_FILE_SETTINGS, {fileno}, settings);
}

std::uint32_t NTAGDNAISO7816Commands::getSDMReadCounter(unsigned char fileno)
{
    const ByteVector data = transmitProtected(DFEV3_INS_GET_FILE_COUNTERS, {fileno}, {});
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 3, LibLogicalAccessException,
                              "Invalid response for GetFileCounters.");
    return static_cast<std::uint32_t>(data[0]) | static_cast<std::uint32_t>(data[1]) << 8 |
           static_cast<std::uint32_t>(data[2]) << 16;
}

ByteVector NTAGDNAISO7816Commands::getOriginalityKey() const
{
    // NXP AN12196
    return BufferHelper::fromHexString("048A9B380AF2EE1B98DC417FECC263F8449C7625CECE82D9B916C992"
                                       "DA209D68422B81EC20B65A66B5102A61596AF3379200599316A00A14"
                                       "10");
}
}

/**
 * \file desfirelightiso7816commands.cpp
 * \brief Commands of the MIFARE DESFire Light.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/desfirelightiso7816commands.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
constexpr unsigned char INS_UPDATE_RECORD = 0xBA;

void appendUInt24(ByteVector &data, unsigned int value)
{
    data.push_back(static_cast<unsigned char>(value & 0xFF));
    data.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
    data.push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
}

void checkISOIdentifier(unsigned short isoFID)
{
    EXCEPTION_ASSERT_WITH_LOG(isoFID != 0x0000 && isoFID != 0x3F00 && isoFID != 0x3FFF &&
                                  isoFID != 0xFFFF,
                              LibLogicalAccessException, "This ISO file identifier is reserved.");
}
}

DESFireLightISO7816Commands::DESFireLightISO7816Commands()
    : DESFireFixedAppISO7816Commands(CMD_DESFIRELIGHTISO7816)
{
}

void DESFireLightISO7816Commands::updateRecord(unsigned char fileno, unsigned int recordNo,
                                               unsigned int offset, const ByteVector &data,
                                               EncryptionMode mode)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty(), LibLogicalAccessException, "No data to write.");
    ByteVector parameters = {fileno};
    appendUInt24(parameters, recordNo);
    appendUInt24(parameters, offset);
    appendUInt24(parameters, static_cast<unsigned int>(data.size()));

    runTransactionCommand([&]() {
        handleWriteData(INS_UPDATE_RECORD, parameters, data, mode);

        if (!shouldTrackTransactionInput(fileno))
            return;
        // TMI = Cmd || FileNo || RecNo || Offset || Length || ZeroPadding (5 bytes) || Data
        ByteVector input = {INS_UPDATE_RECORD};
        input.insert(input.end(), parameters.begin(), parameters.end());
        input.resize(16, 0x00);
        input.insert(input.end(), data.begin(), data.end());
        input.resize((input.size() + 15) / 16 * 16, 0x00);
        transactionMACInput_.appendUpdate(input);
    });
}

void DESFireLightISO7816Commands::deleteTransactionMACFile(unsigned char fileno)
{
    // Same command as DeleteFile of the other DESFire.
    deleteFile(fileno);
}

void DESFireLightISO7816Commands::renameApplication(const ByteVector &dfName,
                                                    unsigned short isoFID)
{
    constexpr size_t MAX_NAME_LENGTH = 16;
    EXCEPTION_ASSERT_WITH_LOG(!dfName.empty() && dfName.size() <= MAX_NAME_LENGTH,
                              LibLogicalAccessException,
                              "The name of the application has 1 to 16 bytes.");
    checkISOIdentifier(isoFID);

    ByteVector data = {static_cast<unsigned char>(0x80 | dfName.size())};
    data.insert(data.end(), dfName.begin(), dfName.end());
    data.resize(1 + MAX_NAME_LENGTH, 0x00);
    BufferHelper::setUShort(data, isoFID);
    setCardConfiguration(0x06, data);

    std::dynamic_pointer_cast<DESFireFixedAppChip>(getChip())->setApplicationName(dfName);
}

void DESFireLightISO7816Commands::renameFiles(const std::vector<DESFireLightFileName> &files)
{
    EXCEPTION_ASSERT_WITH_LOG(files.size() == 1 || files.size() == 2, LibLogicalAccessException,
                              "One or two files can be renamed.");
    const bool withISO = files[0].isoFID != 0;

    ByteVector data = {
        static_cast<unsigned char>((files.size() == 2 ? 0x02 : 0x00) | (withISO ? 0x01 : 0x00))};
    for (const auto &file : files)
    {
        EXCEPTION_ASSERT_WITH_LOG((file.isoFID != 0) == withISO, LibLogicalAccessException,
                                  "Give an ISO identifier to all the files, or to none.");
        data.push_back(file.oldFileno);
        data.push_back(file.newFileno);
        if (withISO)
        {
            checkISOIdentifier(file.isoFID);
            BufferHelper::setUShort(data, file.isoFID);
        }
    }
    setCardConfiguration(0x08, data);
}

void DESFireLightISO7816Commands::configureValueFile(const DESFireLightValueFile &settings)
{
    EXCEPTION_ASSERT_WITH_LOG(settings.lowerLimit <= settings.value &&
                                  settings.value <= settings.upperLimit,
                              LibLogicalAccessException,
                              "The value must be between the lower and upper limits.");

    ByteVector data = {settings.fileno};
    for (const std::int32_t value : {settings.lowerLimit, settings.upperLimit, settings.value})
        BufferHelper::setInt32(data, value);
    data.push_back(static_cast<unsigned char>((settings.freeGetValue ? 0x02 : 0x00) |
                                              (settings.limitedCreditEnabled ? 0x01 : 0x00)));
    setCardConfiguration(0x09, data);
}

ByteVector DESFireLightISO7816Commands::getOriginalityKey() const
{
    // NXP AN12343
    return BufferHelper::fromHexString("040E98E117AAA36457F43173DC920A8757267F44CE4EC5ADD3C54075"
                                       "571AEBBF7B942A9774A1D94AD02572427E5AE0A2DD36591B1FB34FCF"
                                       "3D");
}
}

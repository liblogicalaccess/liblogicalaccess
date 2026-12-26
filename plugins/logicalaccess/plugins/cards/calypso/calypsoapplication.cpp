/**
 * \file calypsoapplication.cpp
 * \brief Calypso application and file informations.
 */

#include <logicalaccess/plugins/cards/calypso/calypsoapplication.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsoatr.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
constexpr unsigned int TAG_NAME         = 0x84;
constexpr unsigned int TAG_FCP          = 0x85;
constexpr unsigned int TAG_FILE         = 0xC1;
constexpr unsigned int TAG_SERIAL       = 0xC7;
constexpr unsigned int TAG_STARTUP_INFO = 0x53;

constexpr size_t SERIAL_SIZE       = 8;
constexpr size_t STARTUP_INFO_SIZE = 7;
constexpr size_t FCP_SIZE          = 23;

/// Call visitor(tag, value) for each object that isn't made of other ones.
template <typename Visitor>
void visitObjects(const ByteVector &data, size_t begin, size_t end, const Visitor &visitor)
{
    const auto next = [&]() -> unsigned int {
        EXCEPTION_ASSERT_WITH_LOG(begin < end, LibLogicalAccessException,
                                  "Truncated Calypso data.");
        return data[begin++];
    };

    while (begin < end)
    {
        unsigned int tag       = next();
        const bool constructed = (tag & 0x20) != 0;
        if ((tag & 0x1F) == 0x1F)
            tag = tag << 8 | next();

        size_t length = next();
        if (length == 0x81)
            length = next();
        else if (length == 0x82)
        {
            length = next() << 8;
            length |= next();
        }
        else
            EXCEPTION_ASSERT_WITH_LOG(length < 0x80, LibLogicalAccessException,
                                      "Bad length in Calypso data.");
        EXCEPTION_ASSERT_WITH_LOG(length <= end - begin, LibLogicalAccessException,
                                  "Truncated Calypso data.");

        if (constructed)
            visitObjects(data, begin, begin + length, visitor);
        else
            visitor(tag, ByteVector(data.begin() + begin, data.begin() + begin + length));
        begin += length;
    }
}

CalypsoProduct productFromType(unsigned char type)
{
    if (type == 0x00 || type == 0xFF)
        return CalypsoProduct::UNKNOWN;
    if (type <= 0x1F)
        return CalypsoProduct::PRIME_REVISION_2;
    if (type >= 0x90 && type <= 0x97)
        return CalypsoProduct::LIGHT;
    if (type >= 0x98 && type <= 0x9F)
        return CalypsoProduct::BASIC;
    return CalypsoProduct::PRIME_REVISION_3;
}

unsigned short toShort(const ByteVector &data, size_t offset)
{
    return static_cast<unsigned short>(data.at(offset) << 8 | data.at(offset + 1));
}

void setSize(CalypsoFile &file, const ByteVector &data, size_t offset)
{
    if (file.type == CalypsoFileType::BINARY)
    {
        file.recordSize   = toShort(data, offset);
        file.recordsCount = 1;
    }
    else
    {
        file.recordSize   = data.at(offset);
        file.recordsCount = data.at(offset + 1);
    }
}
}

CalypsoApplication CalypsoApplication::fromFCI(const ByteVector &fci)
{
    CalypsoApplication application;
    visitObjects(fci, 0, fci.size(), [&](unsigned int tag, const ByteVector &value) {
        if (tag == TAG_NAME)
            application.name = value;
        else if (tag == TAG_SERIAL)
            application.serialNumber = value;
        else if (tag == TAG_STARTUP_INFO)
            application.startupInfo = value;
    });
    EXCEPTION_ASSERT_WITH_LOG(application.serialNumber.size() == SERIAL_SIZE &&
                                  application.startupInfo.size() >= STARTUP_INFO_SIZE,
                              LibLogicalAccessException, "This isn't a Calypso application.");

    const unsigned char type = application.startupInfo[2];
    application.product      = productFromType(type);
    const bool revision3     = application.product == CalypsoProduct::PRIME_REVISION_3;
    if (revision3 || application.product == CalypsoProduct::PRIME_REVISION_2)
    {
        application.hasPIN         = (type & 0x01) != 0;
        application.hasStoredValue = (type & 0x02) != 0;
    }
    application.hasExtendedMode = revision3 && (type & 0x08) != 0;
    application.hasPKI          = revision3 && (type & 0x10) != 0;
    return application;
}

bool CalypsoApplication::isCalypsoATR(const ByteVector &atr)
{
    const auto data = calypso::parseATR(atr);
    return !data.empty() && !calypso::isSAM(data);
}

CalypsoApplication CalypsoApplication::fromATR(const ByteVector &atr)
{
    EXCEPTION_ASSERT_WITH_LOG(isCalypsoATR(atr), LibLogicalAccessException,
                              "This isn't the ATR of a Calypso card.");
    const auto data = calypso::parseATR(atr);

    CalypsoApplication application;
    application.product = CalypsoProduct::PRIME_REVISION_1;
    application.serialNumber.assign(4, 0x00);
    application.serialNumber.insert(application.serialNumber.end(),
                                    data.begin() + calypso::ATR_SERIAL, data.end());
    application.startupInfo.push_back(0x00); // The size of the buffer isn't given.
    application.startupInfo.insert(application.startupInfo.end(), data.begin(),
                                   data.begin() + calypso::ATR_SERIAL);
    return application;
}

CalypsoFile CalypsoFile::fromFCP(const ByteVector &data, CalypsoProduct product)
{
    ByteVector fcp;
    visitObjects(data, 0, data.size(), [&](unsigned int tag, const ByteVector &value) {
        if (tag == TAG_FCP)
            fcp = value;
    });
    EXCEPTION_ASSERT_WITH_LOG(fcp.size() == FCP_SIZE, LibLogicalAccessException,
                              "Bad properties of a Calypso file.");

    CalypsoFile file;
    file.shortId = fcp[0];
    file.type    = static_cast<CalypsoFileType>(fcp[2]);
    if (file.type != CalypsoFileType::DIRECTORY)
        setSize(file, fcp, 3);
    file.accessConditions.assign(fcp.begin() + 5, fcp.begin() + 9);
    file.keyIndexes.assign(fcp.begin() + 9, fcp.begin() + 13);
    file.id = toShort(fcp, product == CalypsoProduct::PRIME_REVISION_2 ? 20 : 21);
    return file;
}

std::vector<CalypsoFile> CalypsoFile::fromList(const ByteVector &data)
{
    std::vector<CalypsoFile> files;
    // Tag C0h has files, but isn't marked as made of other objects.
    visitObjects(data, 0, data.size(), [&](unsigned int, const ByteVector &list) {
        visitObjects(list, 0, list.size(), [&](unsigned int tag, const ByteVector &value) {
            if (tag != TAG_FILE)
                return;
            EXCEPTION_ASSERT_WITH_LOG(value.size() >= 6, LibLogicalAccessException,
                                      "Bad list of Calypso files.");
            CalypsoFile file;
            file.id      = toShort(value, 0);
            file.shortId = value[2];
            file.type    = static_cast<CalypsoFileType>(value[3]);
            setSize(file, value, 4);
            files.push_back(file);
        });
    });
    return files;
}
}

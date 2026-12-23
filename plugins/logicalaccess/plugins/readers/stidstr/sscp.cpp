/**
 * \file sscp.cpp
 * \brief Types of the SSCP v2 protocol.
 */

#include <logicalaccess/plugins/readers/stidstr/sscp.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace sscp
{
ByteVector parseATS(const ByteVector &data)
{
    if (data.empty())
        return {};
    // The ATS starts with its own length, that byte included.
    if (data[0] == data.size())
        return data;
    if (data.size() >= 2 && data[0] == data.size() - 1 && data[1] == data[0])
        return ByteVector(data.begin() + 1, data.end());

    LOG(LogLevel::WARNINGS) << "Inconsistent ATS ignored.";
    return {};
}

SSCPScanEvent parseScanEvent(SSCPScanEventType type, const ByteVector &data)
{
    SSCPScanEvent event = {type, "", {}, false, 0, 0};
    switch (type)
    {
    case SSCPScanEventType::Keyboard:
    {
        EXCEPTION_ASSERT_WITH_LOG(!data.empty() && data.size() >= 1u + data[0],
                                  LibLogicalAccessException, "Truncated keyboard event.");
        static const char KEYS[] = "0123456789*#";
        for (size_t i = 1; i <= data[0]; ++i)
        {
            // The key, and its complement in the other half.
            const uint8_t key = data[i] & 0x0F;
            EXCEPTION_ASSERT_WITH_LOG((data[i] >> 4) == (~key & 0x0F) && key < 12,
                                      LibLogicalAccessException, "Invalid key code.");
            event.keys += KEYS[key];
        }
        break;
    }
    case SSCPScanEventType::Tamper:
        for (uint8_t state : data)
            event.tampers.push_back(state != 0);
        break;
    case SSCPScanEventType::Touch:
        EXCEPTION_ASSERT_WITH_LOG(data.size() >= 5, LibLogicalAccessException,
                                  "Truncated touch event.");
        event.touched = data[0] != 0;
        event.x       = static_cast<uint16_t>((data[1] << 8) | data[2]);
        event.y       = static_cast<uint16_t>((data[3] << 8) | data[4]);
        break;
    case SSCPScanEventType::Inputs: break;
    }
    return event;
}

std::vector<SSCPUHFTag> parseUHFTags(const ByteVector &data)
{
    std::vector<SSCPUHFTag> tags;
    size_t offset = 1;
    for (size_t i = 0; !data.empty() && i < data[0]; ++i)
    {
        EXCEPTION_ASSERT_WITH_LOG(offset < data.size() &&
                                      data.size() - offset >= 4u + data[offset],
                                  LibLogicalAccessException, "Truncated UHF tags.");
        const size_t length = data[offset++];
        SSCPUHFTag tag;
        tag.epc.assign(data.begin() + offset, data.begin() + offset + length);
        offset += length;
        tag.antenna   = data[offset];
        tag.readCount = static_cast<uint16_t>((data[offset + 1] << 8) | data[offset + 2]);
        offset += 3;
        tags.push_back(tag);
    }
    return tags;
}

ByteVector computeProximityMAC(const ByteVector &key, const ByteVector &macData, bool response)
{
    ByteVector message(1, response ? 0x90 : 0xFD);
    message.insert(message.end(), macData.begin(), macData.end());
    const ByteVector cmac = openssl::CMACCrypto::cmac(key, "aes", message);

    ByteVector truncated;
    for (size_t i = 1; i < cmac.size(); i += 2)
        truncated.push_back(cmac[i]);
    return truncated;
}
}
}

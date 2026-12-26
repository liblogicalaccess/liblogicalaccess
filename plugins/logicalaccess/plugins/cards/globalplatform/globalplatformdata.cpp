/**
 * \file globalplatformdata.cpp
 * \brief Reading of the data of GlobalPlatform cards.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformdata.hpp>

#include <logicalaccess/bertlv.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace globalplatform
{
namespace
{
// The object identifier of GlobalPlatform, 1.2.840.114283, then the number of the
// information.
const ByteVector OID_PREFIX          = {0x2A, 0x86, 0x48, 0x86, 0xFC, 0x6B};
constexpr unsigned char OID_VERSION  = 0x02;
constexpr unsigned char OID_PROTOCOL = 0x04;

constexpr unsigned short TAG_OID = 0x06;

/// Get the object identifiers of GlobalPlatform, without their common part.
void findIdentifiers(const std::vector<bertlv::TLVData> &list,
                     std::vector<ByteVector> &found)
{
    for (const auto &item : list)
    {
        const auto &value = item.value;
        if (item.tag == TAG_OID)
        {
            if (value.size() > OID_PREFIX.size() &&
                std::equal(OID_PREFIX.begin(), OID_PREFIX.end(), value.begin()))
                found.emplace_back(value.begin() + OID_PREFIX.size(), value.end());
            continue;
        }
        const auto tagByte = item.tag > 0xFF ? item.tag >> 8 : item.tag;
        if (tagByte & 0x20)
            findIdentifiers(bertlv::parseTLV(value), found);
    }
}
}

void readCardData(const ByteVector &data, GlobalPlatformCardInfo &info)
{
    std::vector<ByteVector> identifiers;
    findIdentifiers(bertlv::parseTLV(data), identifiers);
    for (const auto &identifier : identifiers)
    {
        if (identifier[0] == OID_VERSION && identifier.size() > 1 && info.version.empty())
        {
            for (size_t i = 1; i < identifier.size(); ++i)
                info.version += (i > 1 ? "." : "") + std::to_string(identifier[i]);
        }
        else if (identifier[0] == OID_PROTOCOL && identifier.size() == 3)
        {
            GlobalPlatformProtocol protocol;
            protocol.number = identifier[1];
            protocol.option = identifier[2];
            info.protocols.push_back(protocol);
        }
    }
}

std::vector<GlobalPlatformKeyInfo> readKeyInformation(const ByteVector &data)
{
    std::vector<GlobalPlatformKeyInfo> keys;
    for (const auto &item : bertlv::parseTLV(data))
    {
        if (item.tag == 0xE0)
        {
            const auto content = readKeyInformation(item.value);
            keys.insert(keys.end(), content.begin(), content.end());
        }
        if (item.tag != 0xC0)
            continue;

        const auto &value = item.value;
        // Only the first part of a key in several parts, such as an RSA one.
        const bool isExtended = value.size() > 2 && value[2] == 0xFF;
        EXCEPTION_ASSERT_WITH_LOG(value.size() >= (isExtended ? 6u : 4u),
                                  LibLogicalAccessException,
                                  "Unexpected key information from the card.");
        GlobalPlatformKeyInfo key;
        key.identifier = value[0];
        key.version    = value[1];
        key.type       = isExtended ? value[3] : value[2];
        key.length     = isExtended ? value[4] << 8 | value[5] : value[3];
        keys.push_back(key);
    }
    return keys;
}

void readEntries(const ByteVector &data, std::vector<GlobalPlatformEntry> &entries)
{
    for (const auto &item : bertlv::parseTLV(data))
    {
        if (item.tag != 0xE3)
            continue;
        GlobalPlatformEntry entry;
        for (const auto &field : bertlv::parseTLV(item.value))
        {
            const auto &value = field.value;
            switch (field.tag)
            {
            case 0x4F: entry.aid = value; break;
            case 0x9F70: entry.state = value.empty() ? 0 : value[0]; break;
            case 0xC5:
                // Old cards only have the first byte.
                for (size_t i = 0; i < 3; ++i)
                    entry.privileges =
                        entry.privileges << 8 | (i < value.size() ? value[i] : 0);
                break;
            case 0xC4: entry.package = value; break;
            case 0xCC: entry.securityDomain = value; break;
            case 0xCE: entry.version = value; break;
            case 0x84: entry.modules.push_back(value); break;
            default: break;
            }
        }
        EXCEPTION_ASSERT_WITH_LOG(!entry.aid.empty(), LibLogicalAccessException,
                                  "The card listed something without its AID.");
        entries.push_back(entry);
    }
}

void appendAID(ByteVector &data, const ByteVector &aid)
{
    EXCEPTION_ASSERT_WITH_LOG(aid.size() >= 5 && aid.size() <= 16,
                              LibLogicalAccessException, "An AID has 5 to 16 bytes.");
    data.push_back(static_cast<unsigned char>(aid.size()));
    data.insert(data.end(), aid.begin(), aid.end());
}

void appendWithLength(ByteVector &data, const ByteVector &value)
{
    // Same length as in a TLV.
    const auto encoded = bertlv::encodeTLV(0x00, value);
    data.insert(data.end(), encoded.begin() + 1, encoded.end());
}
}
}

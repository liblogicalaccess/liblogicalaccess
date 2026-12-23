/**
 * \file twiccommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Twic commands.
 */

#include <logicalaccess/plugins/cards/twic/twiccommands.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>
#include <logicalaccess/tlv.hpp>
#include <algorithm>

namespace logicalaccess
{
size_t TwicCommands::getMinimumBytesRepresentation(size_t value)
{
    size_t encodedlength = 0;

    // Will works only in LITTLE ENDIAN representation.
    for (size_t i = sizeof(value) - 1; i > 0 && encodedlength == 0; --i)
    {
        if (reinterpret_cast<unsigned char *>(&value)[i] != 0x00)
        {
            encodedlength = i;
        }
    }

    return (encodedlength + 1);
}

size_t TwicCommands::getValueFromBytes(unsigned char *data, size_t datalength)
{
    size_t value = 0;
    for (size_t i = 0; i < datalength; i++)
    {
        value = (value << 8) | data[i];
    }
    return value;
}

size_t TwicCommands::getMaximumDataObjectLength(int64_t dataObject)
{
    size_t maxlen = 0;

    switch (dataObject)
    {
    case 0x5FC104: maxlen = 57; break;

    case 0xDFC101: maxlen = 40; break;

    case 0x5FC102: maxlen = 2461; break;

    case 0xDFC103: maxlen = 2504; break;

    case 0xDFC10F: maxlen = 920; break;
    default:;
    }

    return maxlen;
}

size_t TwicCommands::getMaximumTagLength(int64_t dataObject, unsigned char tag)
{
    size_t maxlen = 0;

    switch (dataObject)
    {
    case 0x5FC104:
        switch (tag)
        {
        case 0x30: maxlen = 25; break;

        case 0x34: maxlen = 16; break;

        case 0x35: maxlen = 8; break;

        case 0xFE: maxlen = 0; break;
        default:;
        }
        break;

    case 0xDFC101:
        switch (tag)
        {
        case 0xC0: maxlen = 32; break;

        case 0xC1: maxlen = 1; break;

        case 0xC2: maxlen = 1; break;
        default:;
        }
        break;

    case 0x5FC102:
        switch (tag)
        {
        case 0x30: maxlen = 25; break;

        case 0x34: maxlen = 16; break;

        case 0x35: maxlen = 8; break;

        case 0x3E: maxlen = 2400; break;

        case 0xFE: maxlen = 0; break;
        default:;
        }
        break;

    case 0xDFC103:
        switch (tag)
        {
        case 0xBC: maxlen = 2500; break;
        default:;
        }
        break;

    case 0xDFC10F:
        switch (tag)
        {
        case 0xBA: maxlen = 12; break;

        case 0xBB: maxlen = 900; break;

        case 0xFE: maxlen = 0; break;
        default:;
        }
        break;
    default:;
    }

    return maxlen;
}

size_t TwicCommands::getDataObjectLength(int64_t dataObject, bool withObjectLength)
{
    try
    {
        const ByteVector data = getISO7816Commands()->getDataList(dataObject, 0);
        const auto object     = TLV::parse_tlvs_der(data, true, false);
        // The value of the object is wrapped in a single 0x53 tag.
        if (withObjectLength || object.size() != 1)
        {
            return data.size();
        }
        return object[0]->value().size();
    }
    catch (std::exception &)
    {
        return 0;
    }
}

bool TwicCommands::getTagData(std::shared_ptr<TwicLocation> location, void *data,
                              size_t datalen, void *datatag, size_t &datataglen)
{
    const unsigned char *ucdata = reinterpret_cast<unsigned char *>(data);
    const PIVDataObject object(static_cast<uint32_t>(location->dataObject),
                               ByteVector(ucdata, ucdata + datalen));
    if (!object.has(location->tag))
    {
        return false;
    }

    const ByteVector value = object.get(location->tag);
    if (datatag != nullptr)
    {
        if (datataglen < value.size())
        {
            return false;
        }
        std::copy(value.begin(), value.end(), reinterpret_cast<unsigned char *>(datatag));
    }
    datataglen = value.size();
    return true;
}
}

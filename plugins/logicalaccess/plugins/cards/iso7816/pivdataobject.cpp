/**
 * \file pivdataobject.cpp
 * \brief Data objects of PIV cards, and of the cards sharing them such as TWIC.
 */

#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
const uint8_t TAG_WRAPPER         = 0x53;
const size_t FASCN_LENGTH         = 25;
const size_t GUID_LENGTH          = 16;
const size_t EXPIRATION_DATE_SIZE = 8;

/// The only possible length of the value of an element, 0 if it is variable or unknown.
size_t getFixedLength(uint8_t tag)
{
    switch (tag)
    {
    case PIV_TAG_FASCN: return FASCN_LENGTH;
    case PIV_TAG_GUID: return GUID_LENGTH;
    case PIV_TAG_EXPIRATION_DATE: return EXPIRATION_DATE_SIZE;
    default: return 0;
    }
}
}

PIVDataObject::PIVDataObject(uint32_t objectId)
    : objectId_(objectId)
{
}

PIVDataObject::PIVDataObject(uint32_t objectId, const ByteVector &data)
    : objectId_(objectId)
{
    // Cards may use 3 bytes for the length of short elements, so it is not canonical DER.
    content_  = data;
    elements_ = TLV::parse_tlvs_der(content_, true, false);
    if (elements_.size() == 1 && elements_[0]->tag() == TAG_WRAPPER)
    {
        content_  = elements_[0]->value();
        elements_ = TLV::parse_tlvs_der(content_, true, false);
    }
}

PIVDataObject PIVDataObject::fromElement(uint32_t objectId, uint8_t tag, const ByteVector &data)
{
    const size_t fixedLength = getFixedLength(tag);
    if (fixedLength == 0 || data.size() != fixedLength)
    {
        try
        {
            PIVDataObject object(objectId, data);
            if (object.empty() || object.has(tag))
            {
                return object;
            }
        }
        catch (const LibLogicalAccessException &)
        {
            // Not an object: this is the value of the element.
        }
    }

    PIVDataObject object(objectId);
    object.elements_.push_back(std::make_shared<TLV>(tag));
    object.elements_.back()->value(data);
    object.content_ = object.elements_.back()->compute_der();
    return object;
}

uint32_t PIVDataObject::getObjectId() const
{
    return objectId_;
}

bool PIVDataObject::empty() const
{
    return elements_.empty();
}

bool PIVDataObject::has(uint8_t tag) const
{
    return TLV::get_child(elements_, tag, false) != nullptr;
}

ByteVector PIVDataObject::get(uint8_t tag) const
{
    return TLV::get_child(elements_, tag)->value();
}

ByteVector PIVDataObject::getContentWithout(uint8_t tag) const
{
    ByteVector content;
    auto begin = content_.begin();
    for (const auto &element : elements_)
    {
        // Same lengths as the card, whatever their encoding.
        const uint8_t length = *(begin + 1);
        const auto end =
            begin + 2 + (length & 0x80 ? length & 0x7F : 0) + element->value().size();
        if (element->tag() != tag)
        {
            content.insert(content.end(), begin, end);
        }
        begin = end;
    }
    return content;
}

std::shared_ptr<FASCN200BitFormat> PIVDataObject::getFASCN() const
{
    auto format = std::make_shared<FASCN200BitFormat>();
    format->setLinearData(get(PIV_TAG_FASCN));
    return format;
}

ByteVector PIVDataObject::getGUID() const
{
    const ByteVector guid = get(PIV_TAG_GUID);
    EXCEPTION_ASSERT_WITH_LOG(guid.size() == GUID_LENGTH, LibLogicalAccessException,
                              "Bad length for the GUID.");
    return guid;
}

std::string PIVDataObject::getExpirationDate() const
{
    const ByteVector date = get(PIV_TAG_EXPIRATION_DATE);
    EXCEPTION_ASSERT_WITH_LOG(date.size() == EXPIRATION_DATE_SIZE &&
                                  std::all_of(date.begin(), date.end(),
                                              [](uint8_t c) { return c >= '0' && c <= '9'; }),
                              LibLogicalAccessException, "Bad expiration date.");
    return std::string(date.begin(), date.end());
}
}

#include "fake_datatransport.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>
#include <logicalaccess/plugins/cards/twic/twicaccesscontrolcardservice.hpp>
#include <logicalaccess/plugins/cards/twic/twicchip.hpp>
#include <logicalaccess/plugins/cards/twic/twicstoragecardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/twiciso7816commands.hpp>

#include <boost/property_tree/ptree.hpp>

#include <algorithm>

using namespace logicalaccess;

namespace
{
/// 0032-0001-092446-0-1-1112223333-1-1223-2
const ByteVector CARD_FASCN = {0xD0, 0x43, 0x94, 0x58, 0x21, 0x0C, 0x2C, 0x19, 0xA0,
                          0x84, 0x6D, 0x83, 0x68, 0x5A, 0x10, 0x82, 0x10, 0x8C,
                          0xE7, 0x39, 0x84, 0x10, 0x8C, 0xA3, 0xFC};
const ByteVector CARD_GUID  = {0x10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
const ByteVector EXPIRATION  = {'2', '0', '3', '0', '1', '2', '3', '1'};

ByteVector element(uint8_t tag, const ByteVector &value, bool longLength = false)
{
    ByteVector r = {tag};
    if (longLength || value.size() > 0xff)
        r.insert(r.end(), {0x82, uint8_t(value.size() >> 8), uint8_t(value.size())});
    else if (value.size() > 0x7f)
        r.insert(r.end(), {0x81, uint8_t(value.size())});
    else
        r.push_back(uint8_t(value.size()));
    r.insert(r.end(), value.begin(), value.end());
    return r;
}

ByteVector chuid(const ByteVector &signature, bool longLengths = false)
{
    ByteVector r;
    auto add = [&](const ByteVector &e) { r.insert(r.end(), e.begin(), e.end()); };
    add(element(0x30, CARD_FASCN, longLengths));
    add(element(0x34, CARD_GUID, longLengths));
    add(element(0x35, EXPIRATION, longLengths));
    if (!signature.empty())
        add(element(0x3E, signature, longLengths));
    add({0xFE, 0x00});
    return r;
}

void expectCHUID(const PIVDataObject &object)
{
    const auto fascn = object.getFASCN();
    EXPECT_EQ(32, fascn->getAgencyCode());
    EXPECT_EQ(1, fascn->getSystemCode());
    EXPECT_EQ(92446u, fascn->getUid());
    EXPECT_EQ(1112223333u, fascn->getPersonIdentifier());
    EXPECT_EQ(1223, fascn->getOrganizationalIdentifier());
    EXPECT_EQ(CARD_GUID, object.getGUID());
    EXPECT_EQ("20301231", object.getExpirationDate());
}

/// How a card deals with a null expected length.
enum class NullLength
{
    WHOLE,   // As much as possible
    NOTHING, // Success without data
    REFUSED  // 6Cxx with the right length
};

/// A TWIC chip whose card has a single object, and only accepts what the specification has.
struct TwicCard
{
    explicit TwicCard(ByteVector object, uint32_t id = 0x5FC102,
                      NullLength nullLength = NullLength::WHOLE, uint16_t model = 0x0103)
        : transport(std::make_shared<FakeDataTransport>([=](const ByteVector &apdu) {
            return answer(apdu, object, id, nullLength, model);
        }))
        , chip(std::make_shared<TwicChip>())
        , commands(std::make_shared<TwicISO7816Commands>())
        , adapter(std::make_shared<ISO7816ReaderCardAdapter>())
    {
        adapter->setDataTransport(transport);
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);
    }

    ByteVector answer(const ByteVector &apdu, const ByteVector &object, uint32_t id,
                      NullLength nullLength, uint16_t model)
    {
        const ByteVector partialAid = {0xA0, 0x00, 0x00, 0x03, 0x67, 0x20, 0x00, 0x00, 0x01};
        ByteVector select = {0x00, 0xA4, 0x04, 0x00, 0x09};
        select.insert(select.end(), partialAid.begin(), partialAid.end());
        select.push_back(0x00);

        if (apdu == select)
        {
            selected       = true;
            ByteVector aid = partialAid;
            aid.insert(aid.end(), {uint8_t(model >> 8), uint8_t(model)});
            ByteVector r = element(0x61, element(0x4F, aid));
            r.insert(r.end(), {0x90, 0x00});
            return r;
        }

        ByteVector get = {0x00, 0xCB, 0x3F, 0xFF, 0x05, 0x5C, 0x03, uint8_t(id >> 16),
                          uint8_t(id >> 8), uint8_t(id)};
        if (id <= 0xFF)
            get = {0x00, 0xCB, 0x3F, 0xFF, 0x03, 0x5C, 0x01, uint8_t(id)};
        if (apdu.size() == get.size() + 1 && std::equal(get.begin(), get.end(), apdu.begin()))
        {
            if (!selected)
                return {0x69, 0x85};
            remaining = object;
        }
        else if (apdu.size() != 5 || ByteVector(apdu.begin(), apdu.end() - 1) !=
                                         ByteVector({0x00, 0xC0, 0x00, 0x00}))
            return {0x6A, 0x88};

        size_t length = apdu.back();
        if (length == 0 && nullLength == NullLength::NOTHING)
            return {0x90, 0x00};
        if (length == 0 && nullLength == NullLength::REFUSED && remaining.size() < 256)
            return {0x6C, uint8_t(remaining.size())};
        length = std::min<size_t>(length ? length : 256, remaining.size());

        ByteVector r(remaining.begin(), remaining.begin() + length);
        remaining.erase(remaining.begin(), remaining.begin() + length);
        if (remaining.empty())
            r.insert(r.end(), {0x90, 0x00});
        else
            r.insert(r.end(), {0x61, uint8_t(remaining.size() > 0xFF ? 0 : remaining.size())});
        return r;
    }

    ByteVector read(uint64_t object, uint8_t tag)
    {
        transport->sent.clear();
        auto location        = std::make_shared<TwicLocation>();
        location->dataObject = object;
        location->tag        = tag;
        return TwicStorageCardService(chip).readData(location, nullptr, 0, CB_DEFAULT);
    }

    bool selected = false;
    ByteVector remaining;
    std::shared_ptr<FakeDataTransport> transport;
    std::shared_ptr<TwicChip> chip;
    std::shared_ptr<TwicISO7816Commands> commands;
    std::shared_ptr<ISO7816ReaderCardAdapter> adapter;
};
}

TEST(PIVDataObject, parsesCHUID)
{
    const ByteVector signature(2000, 0x5A);
    for (bool longLengths : {false, true})
    {
        const ByteVector content = chuid(signature, longLengths);
        for (const auto &data : {content, element(0x53, content)})
        {
            const PIVDataObject object(PIV_OBJECT_CHUID, data);
            expectCHUID(object);
            EXPECT_EQ(signature, object.get(PIV_TAG_ISSUER_SIGNATURE));
            EXPECT_TRUE(object.has(0xFE));
            EXPECT_FALSE(object.has(PIV_TAG_CERTIFICATE));
            EXPECT_THROW(object.get(PIV_TAG_CERTIFICATE), LibLogicalAccessException);
        }
    }
}

TEST(PIVDataObject, emptyObjects)
{
    for (const auto &data : {ByteVector(), ByteVector({0x53, 0x00})})
    {
        const PIVDataObject object(PIV_OBJECT_CHUID, data);
        EXPECT_TRUE(object.empty());
        EXPECT_THROW(object.getFASCN(), LibLogicalAccessException);
    }
}

TEST(PIVDataObject, rejectsEveryTruncation)
{
    const ByteVector data = element(0x53, chuid(ByteVector(200, 0x5A)));
    for (size_t size = 1; size < data.size(); ++size)
        EXPECT_THROW(PIVDataObject(PIV_OBJECT_CHUID, ByteVector(data.begin(), data.begin() + size)),
                     LibLogicalAccessException)
            << size;
}

TEST(PIVDataObject, rejectsBadValues)
{
    EXPECT_THROW(PIVDataObject(PIV_OBJECT_CHUID, element(0x34, {1, 2})).getGUID(),
                 LibLogicalAccessException);
    EXPECT_THROW(PIVDataObject(PIV_OBJECT_CHUID, element(0x35, ByteVector(8, 0x00))).getExpirationDate(),
                 LibLogicalAccessException);
    EXPECT_THROW(PIVDataObject(PIV_OBJECT_CHUID, element(0x30, {0xD0, 0x43})).getFASCN(),
                 LibLogicalAccessException);
}

TEST(PIVDataObject, fromElement)
{
    const auto id = PIV_OBJECT_PIV_AUTHENTICATION_CERTIFICATE;
    // A certificate is itself a DER sequence, which must not be taken for an object.
    const ByteVector certificate = element(0x30, ByteVector(300, 0x01));
    for (const auto &data : {certificate, element(0x70, certificate),
                             element(0x53, element(0x70, certificate))})
        EXPECT_EQ(certificate, PIVDataObject::fromElement(id, PIV_TAG_CERTIFICATE, data)
                                   .get(PIV_TAG_CERTIFICATE));

    // A CARD_GUID which looks like an element
    ByteVector guid = element(0x34, ByteVector(14, 0x42));
    EXPECT_EQ(guid, PIVDataObject::fromElement(PIV_OBJECT_CHUID, PIV_TAG_GUID, guid).getGUID());
    EXPECT_TRUE(PIVDataObject::fromElement(id, PIV_TAG_CERTIFICATE, {0x53, 0x00}).empty());
}

TEST(Twic, readsEveryTag)
{
    const ByteVector signature(2000, 0x5A);
    const ByteVector object = element(0x53, chuid(signature));
    TwicCard card(object);
    EXPECT_EQ(object, card.read(0x5FC102, 0x00));
    EXPECT_EQ(CARD_FASCN, card.read(0x5FC102, 0x30));
    // Selection, read, then the remaining data by blocks of 256 bytes at most
    EXPECT_EQ(1 + (object.size() + 255) / 256, card.transport->sent.size());
    EXPECT_EQ(CARD_GUID, card.read(0x5FC102, 0x34));
    EXPECT_EQ(EXPIRATION, card.read(0x5FC102, 0x35));
    EXPECT_EQ(signature, card.read(0x5FC102, 0x3E));
    EXPECT_THROW(card.read(0x5FC102, 0x70), LibLogicalAccessException);

    EXPECT_EQ(object.size() - 4, card.commands->getDataObjectLength(0x5FC102));
    EXPECT_EQ(object.size(), card.commands->getDataObjectLength(0x5FC102, true));
}

TEST(Twic, readsFASCNFormat)
{
    TwicCard card(element(0x53, chuid({})));
    const auto format = std::dynamic_pointer_cast<FASCN200BitFormat>(
        TwicAccessControlCardService(card.chip).readFormat(nullptr, nullptr, nullptr));
    ASSERT_TRUE(format);
    EXPECT_EQ(92446u, format->getUid());
}

TEST(Twic, readsEveryLength)
{
    for (auto nullLength : {NullLength::WHOLE, NullLength::NOTHING, NullLength::REFUSED})
        for (size_t size : {1, 100, 252, 253, 254, 255, 256, 257, 300, 511, 512, 513, 2500, 16710})
        {
            const ByteVector object = element(0x53, element(0xBC, ByteVector(size, 0x5A)));
            TwicCard card(object, 0xDFC103, nullLength);
            EXPECT_EQ(object, card.read(0xDFC103, 0x00)) << size;
            EXPECT_EQ(ByteVector(size, 0x5A), card.read(0xDFC103, 0xBC)) << size;
        }
}

TEST(Twic, readsOneByteObject)
{
    const ByteVector object = element(0x7E, element(0x4F, {1, 2, 3}));
    EXPECT_EQ(object, TwicCard(object, 0x7E).read(0x7E, 0x00));
}

TEST(Twic, missingAndEmptyObjects)
{
    TwicCard missing(element(0x53, chuid({})));
    EXPECT_THROW(missing.read(0xDFC103, 0x00), CardException);
    EXPECT_EQ(0u, missing.commands->getDataObjectLength(0xDFC103));

    TwicCard empty({});
    EXPECT_TRUE(empty.read(0x5FC102, 0x00).empty());
    EXPECT_THROW(empty.read(0x5FC102, 0x30), LibLogicalAccessException);
}

TEST(Twic, refusesIncompleteObject)
{
    // The card announces more data but fails, or never sends them.
    for (const auto &end : {ByteVector({0x6F, 0x01}), ByteVector({0x90, 0x00}), ByteVector({0x61, 0x00})})
    {
        TwicCard card({});
        card.adapter->setDataTransport(std::make_shared<FakeDataTransport>([=](const ByteVector &apdu) {
            return apdu[1] == 0xCB ? ByteVector({0x53, 0x04, 0x01, 0x61, 0x00})
                                   : apdu[1] == 0xC0 ? end : ByteVector({0x90, 0x00});
        }));
        EXPECT_THROW(card.read(0x5FC102, 0x00), CardException);
    }

    // The card truncates to the requested length without telling it.
    TwicCard card({});
    card.adapter->setDataTransport(std::make_shared<FakeDataTransport>([=](const ByteVector &apdu) {
        ByteVector r;
        if (apdu[1] == 0xCB && apdu.back() != 0x00)
        {
            r = element(0x53, ByteVector(1000, 0x5A));
            r.resize(apdu.back());
        }
        r.insert(r.end(), {0x90, 0x00});
        return r;
    }));
    EXPECT_THROW(card.read(0x5FC102, 0x00), LibLogicalAccessException);
}

TEST(Twic, dataModel)
{
    for (uint16_t model : {0x0101, 0x0103, 0x0104, 0x8101})
    {
        TwicCard card({}, 0x5FC102, NullLength::WHOLE, model);
        EXPECT_EQ(TWIC_DATA_MODEL_UNKNOWN, card.commands->getDataModel());
        card.commands->selectTWICApplication();
        EXPECT_EQ(model, card.commands->getDataModel());
    }

    // The other group, with only the end of the identifier, then without any information.
    for (bool information : {true, false})
    {
        TwicCard card({});
        card.adapter->setDataTransport(std::make_shared<FakeDataTransport>([=](const ByteVector &apdu) {
            if (apdu[10] != 0x10)
                return ByteVector({0x6A, 0x82});
            ByteVector r;
            if (information)
                r = element(0x61, element(0x4F, {0x10, 0x00, 0x00, 0x01, 0x01, 0x01}));
            r.insert(r.end(), {0x90, 0x00});
            return r;
        }));
        card.commands->selectTWICApplication();
        EXPECT_EQ(information ? TWIC_DATA_MODEL_LEGACY : TWIC_DATA_MODEL_UNKNOWN,
                  card.commands->getDataModel());
    }
}

TEST(Twic, locationKeepsItsTag)
{
    TwicLocation location;
    location.dataObject = 0x5FC102;
    for (unsigned int tag = 0; tag <= 0xFF; ++tag)
    {
        location.tag = static_cast<unsigned char>(tag);
        TwicLocation other;
        other.XmlSerializable::unSerialize(location.XmlSerializable::serialize(), "");
        EXPECT_EQ(tag, other.tag);
        EXPECT_TRUE(location == other);
        ++other.tag;
        EXPECT_FALSE(location == other);
    }

    // Without any tag, as previously written, then invalid
    boost::property_tree::ptree node;
    node.put("DataObject", 0x5FC102);
    location.unSerialize(node);
    EXPECT_EQ(0x00, location.tag);
    node.put("Tag", "48");
    location.unSerialize(node);
    EXPECT_EQ(0x30, location.tag);
    node.put("Tag", "256");
    EXPECT_THROW(location.unSerialize(node), boost::property_tree::ptree_bad_data);
}

TEST(Twic, staticHelpers)
{
    unsigned char length[] = {0x09, 0x9D};
    EXPECT_EQ(2461u, TwicCommands::getValueFromBytes(length, 2));

    ByteVector data      = chuid({});
    auto location        = std::make_shared<TwicLocation>();
    location->dataObject = 0x5FC104;
    location->tag        = 0x34;
    size_t size          = 0;
    EXPECT_TRUE(TwicCommands::getTagData(location, data.data(), data.size(), nullptr, size));
    ASSERT_EQ(16u, size);
    ByteVector value(20, 0xEE);
    size = 15;
    EXPECT_FALSE(TwicCommands::getTagData(location, data.data(), data.size(), value.data(), size));
    size = value.size();
    EXPECT_TRUE(TwicCommands::getTagData(location, data.data(), data.size(), value.data(), size));
    EXPECT_EQ(16u, size);
    EXPECT_EQ(CARD_GUID, ByteVector(value.begin(), value.begin() + 16));
    EXPECT_EQ(0xEE, value[16]);
}

#include "fake_datatransport.hpp"

#include <gtest/gtest.h>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>
#include <logicalaccess/plugins/cards/twic/twicaccesscontrolcardservice.hpp>
#include <logicalaccess/plugins/cards/twic/twicchip.hpp>
#include <logicalaccess/plugins/cards/twic/twicstoragecardservice.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/twiciso7816commands.hpp>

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

/// A TWIC chip whose card has a single object.
struct TwicCard
{
    explicit TwicCard(ByteVector object)
        : transport(std::make_shared<FakeDataTransport>([=](const ByteVector &apdu) {
            ByteVector r;
            if (apdu[1] == 0xCB)
                r = object;
            r.insert(r.end(), {0x90, 0x00});
            return r;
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

    ByteVector read(uint64_t object, uint8_t tag)
    {
        transport->sent.clear();
        auto location        = std::make_shared<TwicLocation>();
        location->dataObject = object;
        location->tag        = tag;
        return TwicStorageCardService(chip).readData(location, nullptr, 0, CB_DEFAULT);
    }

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
    EXPECT_EQ(2u, card.transport->sent.size()); // Selection, then a single read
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
    EXPECT_EQ(ByteVector({0x5F, 0xC1, 0x04}),
              ByteVector(card.transport->sent.back().end() - 4, card.transport->sent.back().end() - 1));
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

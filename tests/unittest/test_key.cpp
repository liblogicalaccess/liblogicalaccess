#include <gtest/gtest.h>

#include <boost/property_tree/ptree.hpp>

#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/cards/tripledeskey.hpp>
#include <logicalaccess/myexception.hpp>

using namespace logicalaccess;

TEST(Key, Equality)
{
    const AES128Key key(ByteVector(16, 0x11)), same(ByteVector(16, 0x11));
    ByteVector data(16, 0x11);
    data[15] = 0x12;
    const AES128Key lastByteDiffers(data), empty, alsoEmpty;

    for (int i = 0; i < 100; ++i)
    {
        ASSERT_TRUE(key == same);
        ASSERT_FALSE(key != same);
        ASSERT_FALSE(key == lastByteDiffers);
        ASSERT_FALSE(key == empty);
        ASSERT_FALSE(empty == key);
        ASSERT_TRUE(empty == alsoEmpty);
    }
}

namespace
{
/// A key whose length depends on its configuration. 0: any length.
class VariableKey : public AES128Key
{
  public:
    explicit VariableKey(size_t length)
        : length(length)
    {
    }

    size_t getLength() const override
    {
        return length;
    }

    size_t length;
};

const std::string SPACED = "00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ff";
}

TEST(KeyString, SpacesAreOptional)
{
    const AES128Key expected(SPACED);
    EXPECT_EQ(SPACED, expected.getString());
    for (const std::string str :
         {"00112233445566778899aabbccddeeff", "00112233 44556677 8899AABB CCDDEEFF",
          " 00 11 22 33 44 55 66 77\t88 99 AA BB CC DD EE FF\r\n"})
        EXPECT_TRUE(expected == AES128Key(str)) << str;
}

TEST(KeyString, EmptyStringClearsTheKey)
{
    EXPECT_TRUE(AES128Key("").isEmpty());
    AES128Key key(SPACED);
    EXPECT_TRUE(key.fromString(""));
    EXPECT_TRUE(key.isEmpty());
}

TEST(KeyString, WrongStringsThrowAndKeepTheKey)
{
    AES128Key key(SPACED);
    for (const std::string str :
         {" ", "00", "00 11 22", "00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee",
          "00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee f",
          "00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ZZ",
          "00 11 2 233 44 55 66 77 88 99 aa bb cc dd ee ff",
          "00-11-22-33-44-55-66-77-88-99-aa-bb-cc-dd-ee-ff",
          "00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee \xe9\xe9"})
    {
        EXPECT_THROW(AES128Key{str}, LibLogicalAccessException) << str;
        EXPECT_THROW(key.fromString(str), LibLogicalAccessException) << str;
        EXPECT_EQ(SPACED, key.getString());
    }
}

TEST(KeyString, ErrorsDoNotShowTheKey)
{
    try
    {
        AES128Key key("DEADBEEF");
        FAIL();
    }
    catch (const std::exception &e)
    {
        const std::string message = e.what();
        EXPECT_EQ(std::string::npos, message.find("DE"));
        EXPECT_NE(std::string::npos, message.find("4 bytes instead of 16"));
    }
}

TEST(KeyString, FollowsTheLengthOfTheKey)
{
    VariableKey key(2);
    EXPECT_TRUE(key.fromString("8080"));
    EXPECT_EQ((ByteVector{0x80, 0x80}), key.getData());

    key.length = 4;
    EXPECT_THROW(key.fromString("8080"), LibLogicalAccessException);
    EXPECT_TRUE(key.fromString("01 02 03 04"));
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), key.getData());

    // The additional bytes are ignored.
    EXPECT_TRUE(key.fromString("01 02 03 04 05"));
    EXPECT_EQ((ByteVector{1, 2, 3, 4}), key.getData());
}

TEST(KeyString, AnyLength)
{
    VariableKey key(0);
    for (const size_t size : {1, 3, 40})
    {
        std::string str;
        for (size_t i = 0; i < size; ++i)
            str += "5A ";
        EXPECT_TRUE(key.fromString(str));
        EXPECT_EQ(ByteVector(size, 0x5A), key.getData());
    }
    EXPECT_THROW(key.fromString("5A 5"), LibLogicalAccessException);
}

TEST(KeyString, SavedKeysAreReadBack)
{
    for (const bool cipher : {false, true})
    {
        for (const std::string str : {SPACED, std::string()})
        {
            TripleDESKey key(str), restored;
            key.setStoreCipheredData(cipher);
            boost::property_tree::ptree tree;
            key.serialize(tree);
            restored.unSerialize(tree.get_child(key.getDefaultXmlNodeName()));
            EXPECT_TRUE(key == restored);
            EXPECT_EQ(str.empty(), restored.isEmpty());
        }
    }
}

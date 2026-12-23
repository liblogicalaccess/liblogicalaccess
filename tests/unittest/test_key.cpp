#include <gtest/gtest.h>

#include <logicalaccess/cards/aes128key.hpp>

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

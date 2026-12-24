#include <gtest/gtest.h>
#include "logicalaccess/asn1.hpp"


TEST(test_asn1, encode_oid)
{
    using namespace logicalaccess;

	ASSERT_EQ(
        ASN1::encode_oid(std::vector<unsigned int>({1, 3, 6, 1, 4, 1, 311, 21, 20})),
        ByteVector({0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x15, 0x14}));

    ASSERT_EQ(ASN1::encode_oid("1.3.6.1.4.1.311.21.20"),
              ByteVector({0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x15, 0x14}));

	ASSERT_EQ(ASN1::encode_oid("1.3.6.1.4.1.29240"),
              ByteVector({0x2B, 0x06, 0x01, 0x04, 0x01, 0x81, 0xE4, 0x38}));
}

TEST(test_asn1, encode_oid_at_the_limits_of_a_byte)
{
    using namespace logicalaccess;

    // 7 bits per byte
    ASSERT_EQ(ASN1::encode_oid(std::vector<unsigned int>({1, 2, 0, 127, 128, 16383, 16384})),
              ByteVector({0x2A, 0x00, 0x7F, 0x81, 0x00, 0xFF, 0x7F, 0x81, 0x80, 0x00}));
}

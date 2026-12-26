#include "logicalaccess/lla_fwd.hpp"
#include "logicalaccess/plugins/readers/pcsc/atrparser.hpp"
#include <gtest/gtest.h>
#include <iostream>

using namespace logicalaccess;

TEST(test_atr_parser, test_1)
{
    ASSERT_EQ("DESFire",
              ATRParser::guessCardType(ByteVector{0x3b, 0x81, 0x80, 0x1, 0x80, 0x80}));

    ASSERT_EQ("Mifare1K", ATRParser::guessCardType(ByteVector{
                              0x3b, 0x8f, 0x80, 0x1, 0x80, 0x4f, 0xc, 0xa0, 0, 0,
                              3,    6,    3,    0,   1,    0,    0,   0,    0, 0x6a}));

    ASSERT_EQ("HIDiClass16KS", ATRParser::guessCardType(ByteVector{
                                   0x3b, 0x8f, 0x80, 1, 0x80, 0x4f, 0xc, 0xa0, 0, 0,
                                   3,    6,    0xa,  0, 0x1a, 0,    0,   0,    0, 0x78}));
    ASSERT_EQ("HIDiClass16KS",
              ATRParser::guessCardType("3B8F8001804F0CA0000003060A001A0000000078"));

    ASSERT_EQ("HIDiClass2KS",
              ATRParser::guessCardType("3B8F8001804F0CA0000003060A0018000000007A"));

    ASSERT_EQ("ISO15693",
              ATRParser::guessCardType("3B8F8001804F0CA0000003060B00140000000077"));
    ASSERT_EQ("HIDiClass8x2KS",
              ATRParser::guessCardType("3B8F8001804F0CA0000003060A001C000000007E"));
}

TEST(test_atr_parser, test_hardcoded)
{
    ASSERT_EQ("UNKNOWN",
              ATRParser::guessCardType("3B8F8001804F0CA0000003064000000000000028"));
    ASSERT_EQ("Prox", ATRParser::guessCardType("3B8F8001804F0CA0000003064000000000000028",
                                               PCSC_RUT_OMNIKEY_XX27));

    // A Mifare Plus in security level 1 has the ATR of a Mifare Classic.
    ASSERT_EQ("Mifare1K",
              ATRParser::guessCardType("3B8F8001804F0CA000000306030001000000006A",
                                       PCSC_RUT_ACS_ACR_1222L));
    ASSERT_EQ("Mifare4K",
              ATRParser::guessCardType("3B8F8001804F0CA0000003060300020000000069"));

    // The security level and the size are read from the card.
    ASSERT_EQ("MifarePlusS", ATRParser::guessCardType("3B878001C1052F2F0035C730"));
    ASSERT_EQ("MifarePlusX", ATRParser::guessCardType("3B878001C1052F2F01BCD6A9"));
}

TEST(test_atr_parser, test_cps)
{
    ASSERT_EQ("CPS3",
              ATRParser::guessCardType("3B8F80010031B86404B0ECC1739401808290000E"));
    // Contactless CPS4 cards look like any DESFire
    ASSERT_EQ("DESFire", ATRParser::guessCardType("3B8180018080"));
}

TEST(test_atr_parser, test_calypso)
{
    // Montreal, Lisbon and Bordeaux transport cards
    ASSERT_EQ("Calypso", ATRParser::guessCardType("3B5F9600805A3F0608201223C42F0E8D829000"));
    ASSERT_EQ("Calypso", ATRParser::guessCardType("3B6F0000805A08060820020011223344829000"));
    ASSERT_EQ("Calypso", ATRParser::guessCardType("3B6F0000805A08030300000002C883CB829200"));
    // SAM-S1 E1, then SAM-C1
    ASSERT_EQ("CalypsoSAM", ATRParser::guessCardType("3B3F9600805A2380E1083108AE0136DD829000"));
    ASSERT_EQ("CalypsoSAM", ATRParser::guessCardType("3B3F9600805A4880C120501711223344829000"));
    // Not the end of such an ATR
    ASSERT_NE("Calypso", ATRParser::guessCardType("3B6B0000805A4458544F4B454E3031"));
}

TEST(test_atr_parser, test_truncated)
{
    // T0 announces more bytes than there are: the parser must not read past the end.
    const ByteVector atr = {0x3B, 0x8F, 0x80, 0x01, 0x80, 0x4F, 0x0C, 0xA0, 0x00, 0x00,
                            0x03, 0x06, 0x0B, 0x00, 0x14, 0x00, 0x00, 0x00, 0x00, 0x77};
    for (size_t size = 0; size < atr.size(); ++size)
    {
        const ByteVector truncated(atr.begin(), atr.begin() + size);
        try
        {
            ATRParser::guessCardType(truncated);
        }
        catch (const std::exception &)
        {
        }
    }
}

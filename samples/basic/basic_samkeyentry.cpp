/**
 * \file basic_samkeyentry.cpp
 * \brief SAMKeyEntry serialization, deserialization and SET handling tests,
 * followed by a read-only validation against a physical SAM AV3.
 *
 * Phase 1 runs offline. Phase 2 requires a SAM in the SAM reader (LLA_TEST_SAM_READER) :
 * key entries are only read, never written.
 *
 * This test intentionally remains an integration or functional test rather than a unit-test abstraction.
 * The goal is to preserve exhaustive hardware level validation while making
 * ownership, lifecycle, invariants and diagnostics explicit
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <sstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>
#include <type_traits>

#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>

#include <logicalaccess/plugins/cards/samav/samkeyentry.hpp>
#include <logicalaccess/plugins/cards/samav/sambasickeyentry.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav3iso7816commands.hpp>

#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>

#include <common/test_format.hpp>
#include <common/test_log.hpp>
#include <common/test_reader.hpp>
#include <common/test_runner.hpp>
#include <common/test_assert.hpp>

using namespace basic_test;

namespace
{

// =================================================
// Configuration
// =================================================

/*
 * IMPORTANT :
 * This test suite intentionally contains NO SAM key writing command.
 * The only SAM command used against a physical SAM is SAM_GetKeyEntry()
 *
 * Host authentication is also performed, because real KST read requires an authenticated SAM session.
 *
 * There is no : changeKey, SET update, ExtSET update, key import/export, key deletion/creation
 */

constexpr bool REAUTH_AFTER_EACH_TEST = false;

/*
 * Read only slots to inspect on the real SAM.
 *
 * More slots can be added but SAM_GetKeyEntry may expose sensitive information to the host.
 * The test never prints key material.
 */
const std::vector<std::uint8_t> LIVE_KEY_SLOTS = {0x00};

// =================================================
// Byte comparison helpers
// =================================================

template <typename T>
bool rawObjectEquals(const T &lhs, const T &rhs)
{
    static_assert(std::is_trivially_copyable<T>::value, "rawObjectEquals requires trivially copyable types.");
    return std::memcmp(&lhs, &rhs, sizeof(T)) == 0;
}

template <typename T>
void requireRawObjectEqual(const T &actual, const T &expected, const std::string &message)
{
    if (!rawObjectEquals(actual, expected))
        throw TestFailure(message);
}

// =================================================
// SET structure inspection
// =================================================

template <typename T>
void requireSETStructureIsValid(const std::string &name)
{
    requireEqual(sizeof(T), static_cast<std::size_t>(16), name + " must contain exactly 16 bytes.");
}

// =================================================
// SET encode/decode tests
// =================================================

template <typename SET>
void testSETRoundTrip(const std::string &name)
{
    requireSETStructureIsValid<SET>(name);

    // Each of the 16 structure bytes contains either 0 or 1
    SET original{};

    unsigned char *raw = reinterpret_cast<unsigned char *>(&original);

    for (std::size_t i = 0; i < sizeof(SET); ++i)
        raw[i] = static_cast<unsigned char>((i % 3U) == 0U);

    unsigned char encoded[2] = {0, 0};
    logicalaccess::samav_detail::encodeSET(original, encoded);

    const SET decoded = logicalaccess::samav_detail::decodeSET<SET>(encoded);
    requireRawObjectEqual(decoded, original, name + " encode/decode round-trip failed.");
}

template <typename SET>
void testSETAllBits(const std::string &name)
{
    requireSETStructureIsValid<SET>(name);

    /*
     * Test each individual bit independently to catch :
     * - reversed bit order
     * - reversed byte order
     * - off-by-one errors
     * - wrong shift direction
     */
    for (std::size_t byteIndex = 0; byteIndex < 2; ++byteIndex)
    {
        for (std::size_t bitIndex = 0; bitIndex < 8; ++bitIndex)
        {
            SET original{};

            unsigned char *raw = reinterpret_cast<unsigned char *>(&original);
            raw[byteIndex * 8U + bitIndex] = 1;

            unsigned char encoded[2] = {0, 0};
            logicalaccess::samav_detail::encodeSET(original, encoded);

            const unsigned char expected = static_cast<unsigned char>(1U << bitIndex);
            requireEqual(encoded[byteIndex], expected, name + " encoded wrong bit position");

            const SET decoded = logicalaccess::samav_detail::decodeSET<SET>(encoded);
            requireRawObjectEqual(decoded, original, name + " individual-bit round-trip failed");
        }
    }
}

// =================================================
// Synthetic KST information
// =================================================

template <typename T>
T makeSyntheticInformation()
{
    T information{};
    unsigned char *raw = reinterpret_cast<unsigned char *>(&information);

    for (std::size_t i = 0; i < sizeof(T); ++i)
        raw[i] = static_cast<unsigned char>((0x11U + (i * 0x17U)) & 0xFFU);

    return information;
}

/*
 * ExtSET fields have version specific sizes.
 *
 * This function gives AV2/AV3 deterministic synthetic values so the extra serialization bytes are exercised
 */
template <>
logicalaccess::KeyEntryAV2Information makeSyntheticInformation<logicalaccess::KeyEntryAV2Information>()
{
    logicalaccess::KeyEntryAV2Information information{};

    information.desfireAid[0] = 0x12;
    information.desfireAid[1] = 0x34;
    information.desfireAid[2] = 0x56;

    information.desfirekeyno = 0x21;
    information.cekno        = 0x32;
    information.cekv         = 0x43;
    information.kuc          = 0x54;

    information.set[0] = 0x18;
    information.set[1] = 0xA5;

    information.vera = 0x65;
    information.verb = 0x76;
    information.verc = 0x87;

    information.ExtSET = 0x98;

    return information;
}

template <>
logicalaccess::KeyEntryAV3Information makeSyntheticInformation<logicalaccess::KeyEntryAV3Information>()
{
    logicalaccess::KeyEntryAV3Information information{};

    information.desfireAid[0] = 0x12;
    information.desfireAid[1] = 0x34;
    information.desfireAid[2] = 0x56;

    information.desfirekeyno = 0x21;
    information.cekno        = 0x32;
    information.cekv         = 0x43;
    information.kuc          = 0x54;

    information.set[0] = 0x38;
    information.set[1] = 0xA5;

    information.vera = 0x65;
    information.verb = 0x76;
    information.verc = 0x87;

    information.ExtSET    = 0x1234;
    information.keyNoAEK  = 0x56;
    information.keyVerAEK = 0x78;

    return information;
}

// =================================================
// Synthetic SET values
// =================================================

template <typename SET>
SET makeSyntheticSET()
{
    SET set{};
    unsigned char *raw = reinterpret_cast<unsigned char *>(&set);

    for (std::size_t i = 0; i < sizeof(SET); ++i)
        raw[i] = static_cast<unsigned char>((i % 2U) != 0U);

    return set;
}

// =================================================
// KST object construction helpers
// =================================================

template <typename Entry>
void initialiseSyntheticKeyMaterial(Entry &entry, logicalaccess::SAMKeyType keyType)
{
    const std::size_t keyLength = [&keyType]()
    {
        switch (keyType)
        {
        case logicalaccess::SAMKeyType::SAM_KEY_MIFARE:
        case logicalaccess::SAMKeyType::SAM_KEY_DES:
        case logicalaccess::SAMKeyType::SAM_KEY_AES128:
            return static_cast<std::size_t>(SAM_KEY_SIZE_128);

        case logicalaccess::SAMKeyType::SAM_KEY_3K3DES:
        case logicalaccess::SAMKeyType::SAM_KEY_AES192:
            return static_cast<std::size_t>(SAM_KEY_SIZE_192);

        case logicalaccess::SAMKeyType::SAM_KEY_AES256:
            return static_cast<std::size_t>(SAM_KEY_SIZE_256);

        default: throw std::invalid_argument("Unsupported synthetic SAM key type.");
        }
    }();

    std::vector<ByteVector> keys;

    const unsigned char keyCount = [&keyType]()
    {
        switch (keyType)
        {
        case logicalaccess::SAMKeyType::SAM_KEY_MIFARE:
        case logicalaccess::SAMKeyType::SAM_KEY_DES:
        case logicalaccess::SAMKeyType::SAM_KEY_AES128:
            return static_cast<unsigned char>(3);

        case logicalaccess::SAMKeyType::SAM_KEY_3K3DES:
        case logicalaccess::SAMKeyType::SAM_KEY_AES192:
            return static_cast<unsigned char>(2);

        case logicalaccess::SAMKeyType::SAM_KEY_AES256:
            return static_cast<unsigned char>(1);

        default: throw std::invalid_argument("Unsupported synthetic SAM key type.");
        }
    }();

    for (unsigned char keyIndex = 0; keyIndex < keyCount; ++keyIndex)
    {
        ByteVector key(keyLength);

        for (std::size_t i = 0; i < keyLength; ++i)
            key[i] = static_cast<unsigned char>((0x10U + keyIndex * 0x20U + i) & 0xFFU);

        keys.push_back(key);
    }

    entry.setKeysData(keys, keyType);
}

// =================================================
// Information comparison
// =================================================

template <typename T>
void requireKeyInformationEqual(const T &actual, const T &expected)
{
    requireRawObjectEqual(actual, expected, "KST key entry information changed during round-trip.");
}

// =================================================
// Offline SAMKeyEntry serialization tests
// =================================================

template <typename Entry, typename SET>
void testSAMKeyEntryRoundTrip(const std::string &name, logicalaccess::SAMKeyType keyType)
{
    log::tagged("ROUND-TRIP", name);

    Entry original;
    original.setKeyType(keyType);

    initialiseSyntheticKeyMaterial(original, keyType);

    const auto information = makeSyntheticInformation<typename Entry::KeyEntryInformationType>();

    // If current SAMKeyEntry implementation doesn't have a type alias named KeyEntryInformationType
    original.setKeyEntryInformation(information);

    const SET syntheticSET = makeSyntheticSET<SET>();
    original.setSET(syntheticSET);

    original.setSETKeyTypeFromKeyType();

    // Re-read the information after setKeysData() writes the key type into SET
    const auto expectedInformation = original.getKeyEntryInformation();

    log::taggedField("ROUND-TRIP", "supplied key type", hexValue(static_cast<unsigned int>(keyType)));
    log::taggedField("ROUND-TRIP", "entry key type", hexValue(static_cast<unsigned int>(original.getKeyType())));

    requireEqual(original.getKeyType(), keyType, name + " synthetic entry key type mismatch.");

    const ByteVector serialized = original.serializeKSTKeyEntry();

    log::taggedField("ROUND-TRIP", "serialized size", std::to_string(serialized.size()) + " bytes");
    log::taggedField("ROUND-TRIP", "serialized bytes", toHex(serialized, " "));

    require(!serialized.empty(), name + " produced empty KST serialization.");

    // Deserialize into completely independent object
    Entry restored;
    restored.deserializeKSTKeyEntry(serialized.data(), serialized.size(), keyType);
    requireEqual(restored.getKeyType(), original.getKeyType(), name + " key type changed after deserialization.");
    requireEqual(restored.getKeyNb(), original.getKeyNb(), name + " key count changed after deserialization.");
    requireEqual(restored.getLength(), original.getLength(), name + " key length changed after deserialization.");

    auto expectedRoundTripInformation = expectedInformation;
    if (original.getKeyNb() < 3)
        expectedRoundTripInformation.verc = 0;
    if (original.getKeyNb() < 2)
        expectedRoundTripInformation.verb = 0;

    requireKeyInformationEqual(restored.getKeyEntryInformation(), expectedRoundTripInformation);

    // SET structure round-trip
    const SET restoredSET = restored.getSETStruct();
    const SET originalSET = original.getSETStruct();

    requireRawObjectEqual(restoredSET, originalSET, name + " SET structure changed after KST round-trip.");

    // Serialize again to check if serializer is deterministic : it must produce byte-for-byte identical KST 
    const ByteVector reserialized = restored.serializeKSTKeyEntry();

    requireEqual(reserialized, serialized, name + " serialize/deserialize/serialize is not byte-stable");
    log::taggedField("ROUND-TRIP", "key count", static_cast<unsigned int>(restored.getKeyNb()));
    log::taggedField("ROUND-TRIP", "key size", std::to_string(restored.getLength()) + " bytes");
    log::pass("[ROUND-TRIP] " + name + " : OK");
}

// =================================================
// Metadata-only round-trip
// =================================================

void checkMetadataExtra(const logicalaccess::KeyEntryAV1Information &,
                        const logicalaccess::KeyEntryAV1Information &,
                        const std::string &)
{
    // SAM AV1 has no ExtSET
}

void checkMetadataExtra(const logicalaccess::KeyEntryAV2Information &restoredInfo,
                        const logicalaccess::KeyEntryAV2Information &originalInfo,
                        const std::string &name)
{
    requireEqual(restoredInfo.ExtSET, originalInfo.ExtSET, name + " ExtSET changed during metadata round-trip");
}

void checkMetadataExtra(const logicalaccess::KeyEntryAV3Information &restoredInfo,
                        const logicalaccess::KeyEntryAV3Information &originalInfo,
                        const std::string &name)
{
    requireEqual(restoredInfo.ExtSET, originalInfo.ExtSET,
                 name + " ExtSET changed during metadata round-trip.");

    requireEqual(restoredInfo.keyNoAEK, originalInfo.keyNoAEK,
                 name + " keyNoAEK changed during metadata round-trip.");

    requireEqual(restoredInfo.keyVerAEK, originalInfo.keyVerAEK,
                 name + " keyVerAEK changed during metadata round-trip.");
}

template <typename Entry>
void testMetadataRoundTrip(const std::string &name, logicalaccess::SAMKeyType keyType)
{
    Entry original;

    initialiseSyntheticKeyMaterial(original, keyType);

    const auto information = makeSyntheticInformation<typename Entry::KeyEntryInformationType>();
    original.setKeyEntryInformation(information);

    const ByteVector serialized = original.serializeKSTKeyEntry();
    const std::size_t keyLength = original.getLength();

    require(serialized.size() > keyLength, name + " serialized entry contains no metadata.");

    Entry restored;

    restored.deserializeKSTKeyEntryInformation(serialized.data() + keyLength, serialized.size() - keyLength, keyType);

    const auto &restoredInfo = restored.getKeyEntryInformation();
    const auto &originalInfo = original.getKeyEntryInformation();

    require(std::memcmp(restoredInfo.desfireAid, originalInfo.desfireAid, sizeof(originalInfo.desfireAid)) == 0,
            name + " DF_AID changed during metadata round-trip.");

    requireEqual(restoredInfo.desfirekeyno, originalInfo.desfirekeyno,
                 name + " desfirekeyno changed during metadata round-trip.");
    requireEqual(restoredInfo.cekno, originalInfo.cekno,
                 name + " cekno changed during metadata round-trip.");
    requireEqual(restoredInfo.cekv, originalInfo.cekv,
                 name + " cekv changed during metadata round-trip.");
    requireEqual(restoredInfo.kuc, originalInfo.kuc,
                 name + " kuc changed during metadata round-trip.");

    require(std::memcmp(restoredInfo.set, originalInfo.set, sizeof(originalInfo.set)) == 0,
            name + " SET changed during metadata round-trip.");

    requireEqual(restoredInfo.vera, originalInfo.vera,
                 name + " vera changed during metadata round-trip.");

    if (original.getKeyNb() >= 2)
    {
        requireEqual(restoredInfo.verb, originalInfo.verb, name + " verb changed during metadata round-trip.");
    }
    else
    {
        requireEqual(restoredInfo.verb, static_cast<unsigned char>(0), name + " verb should be zero for a 1 key entry.");
    }

    if (original.getKeyNb() >= 3)
    {
        requireEqual(restoredInfo.verc, originalInfo.verc,
                     name + " verc changed during metadata round-trip.");
    }
    else
    {
        requireEqual(restoredInfo.verc, static_cast<unsigned char>(0),
                     name + " verc should be zero for an entry with fewer than 3 keys.");
    }

    checkMetadataExtra(restoredInfo, originalInfo, name);

    log::pass("[METADATA] " + name + " : OK");
}

// =================================================
// Malformed KST tests
// =================================================

template <typename Entry>
void testMalformedKST(const std::string &name, logicalaccess::SAMKeyType keyType)
{
    Entry original;

    initialiseSyntheticKeyMaterial(original, keyType);

    const auto information = makeSyntheticInformation<typename Entry::KeyEntryInformationType>();
    original.setKeyEntryInformation(information);

    const ByteVector serialized = original.serializeKSTKeyEntry();
    require(!serialized.empty(), name + " generated no serialized data");

    // Truncated input
    if (serialized.size() > 1)
    {
        ByteVector truncated = serialized;
        truncated.pop_back();
        expectThrows([&keyType, &truncated]()
                      {
                          Entry restored;
                          restored.deserializeKSTKeyEntry(truncated.data(), truncated.size(), keyType);
                      }, name + " truncated KST");
    }

    // Trailing garbage
    {
        ByteVector withTrailingData = serialized;
        withTrailingData.push_back(0xEE);
        expectThrows([&keyType, &withTrailingData]()
                      {
                          Entry restored;
                          restored.deserializeKSTKeyEntry(withTrailingData.data(), withTrailingData.size(), keyType);
                      }, name + " trailing KST bytes");
    }

    // Null pointer with non-zero size
    expectThrows([&keyType, &serialized]()
                  {
                      Entry restored;
                      restored.deserializeKSTKeyEntry(nullptr, serialized.size(), keyType);
                  }, name + " null KST buffer");

    // Wrong key type (choose another valid key type)
    logicalaccess::SAMKeyType wrongType = logicalaccess::SAMKeyType::SAM_KEY_AES256;

    if (keyType == logicalaccess::SAMKeyType::SAM_KEY_AES256)
        wrongType = logicalaccess::SAMKeyType::SAM_KEY_AES128;

    expectThrows([&serialized, &wrongType]()
                  {
                      Entry restored;
                      restored.deserializeKSTKeyEntry(serialized.data(), serialized.size(), wrongType);
                  }, name + " wrong key type");

    log::pass("[MALFORMED INPUT] " + name + " : OK");
}

// =================================================
// SET public API tests
// =================================================

template <typename Entry, typename SET>
void testPublicSETAPI(const std::string &name)
{
    Entry entry;
    const SET expected = makeSyntheticSET<SET>();
    entry.setSET(expected);

    const SET actual = entry.getSETStruct();
    requireRawObjectEqual(actual, expected, name + " setSET/getSETStruct round-trip failed.");

    // Test raw SET setter
    const unsigned char rawSET[2] = {0xA5, 0x5A};
    entry.setSET(rawSET);

    const auto information = entry.getKeyEntryInformation();
    requireEqual(information.set[0], rawSET[0], name + " raw SET byte 0 was not stored.");
    requireEqual(information.set[1], rawSET[1], name + " raw SET byte 1 was not stored.");

    // Null pointer must be rejected
    expectThrows([&entry]() { entry.setSET(nullptr); }, name + " null SET");

    log::pass("[PUBLIC SET API] " + name + " : OK");
}

// =================================================
// key-type / SET integration tests
// =================================================

template <typename Entry>
void testKeyTypeSynchronization(const std::string &name, logicalaccess::SAMKeyType keyType)
{
    Entry entry;
    initialiseSyntheticKeyMaterial(entry, keyType);

    const auto &information = entry.getKeyEntryInformation();

    // setKeysData() calls setSETKeyTypeFromKeyType()
    const unsigned char encodedKeyType = static_cast<unsigned char>(
        information.set[0] & logicalaccess::samav_detail::SAMKeyEntryKSTTraits<
                                 typename Entry::KeyEntryInformationType,
                                 typename Entry::SETType>::keyTypeMask);

    requireEqual(encodedKeyType, static_cast<unsigned char>(keyType), name + " key type was not synchronized into SET");

    // modify SET to contain the key type and verify extraction
    entry.setKeyTypeFromSET();
    requireEqual(entry.getKeyType(), keyType, name + " key type could not be recovered from SET");

    log::pass("[KEY TYPE / SET] " + name + " : OK");
}

// =================================================
// Offline suite
// =================================================

/** \brief Phase 1 : serialization, deserialization and SET encoding tests (no SAM required). */
int runOfflineTests()
{
    log::section("OFFLINE SAMKeyEntry TESTS");
    log::info("No reader. No SAM. No APDU. No key-writing operation.");

    TestSuite suite("OFFLINE SAMKeyEntry");

    // -------------------------------------------------
    // Structure layout
    // -------------------------------------------------

    suite.add("SETAV1 layout", []() { requireSETStructureIsValid<logicalaccess::SETAV1>("SETAV1"); });
    suite.add("SETAV2 layout", []() { requireSETStructureIsValid<logicalaccess::SETAV2>("SETAV2"); });
    suite.add("SETAV3 layout", []() { requireSETStructureIsValid<logicalaccess::SETAV3>("SETAV3"); });

    // -------------------------------------------------
    // SET codec
    // -------------------------------------------------

    suite.add("SETAV1 encode/decode", []() { testSETRoundTrip<logicalaccess::SETAV1>("SETAV1"); });
    suite.add("SETAV2 encode/decode", []() { testSETRoundTrip<logicalaccess::SETAV2>("SETAV2"); });
    suite.add("SETAV3 encode/decode", []() { testSETRoundTrip<logicalaccess::SETAV3>("SETAV3"); });
    suite.add("SETAV1 individual-bit encoding", []() { testSETAllBits<logicalaccess::SETAV1>("SETAV1"); });
    suite.add("SETAV2 individual-bit encoding", []() { testSETAllBits<logicalaccess::SETAV2>("SETAV2"); });
    suite.add("SETAV3 individual-bit encoding", []() { testSETAllBits<logicalaccess::SETAV3>("SETAV3"); });

    // -------------------------------------------------
    // SAM AV1
    // -------------------------------------------------

    suite.add("SAMKeyEntry AV1 / 128-bit / 3 keys",
                  []()
                  {
                      using Entry = logicalaccess::SAMKeyEntry<
                          logicalaccess::KeyEntryAV1Information, logicalaccess::SETAV1>;
                      testSAMKeyEntryRoundTrip<Entry, logicalaccess::SETAV1>(
                          "AV1", logicalaccess::SAMKeyType::SAM_KEY_AES128);
                  });

    suite.add("SAMKeyEntry AV1 metadata",
        []()
        {
            using Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV1Information, logicalaccess::SETAV1>;
            testMetadataRoundTrip<Entry>("AV1", logicalaccess::SAMKeyType::SAM_KEY_AES128);
        });

    suite.add("SAMKeyEntry AV1 malformed input",
        []()
        {
            using Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV1Information, logicalaccess::SETAV1>;
            testMalformedKST<Entry>("AV1", logicalaccess::SAMKeyType::SAM_KEY_AES128);
        });

    suite.add("SAMKeyEntry AV1 SET API",
                  []()
                  {
                      using Entry = logicalaccess::SAMKeyEntry<
                          logicalaccess::KeyEntryAV1Information, logicalaccess::SETAV1>;
                      testPublicSETAPI<Entry, logicalaccess::SETAV1>("AV1");
                  });

    // -------------------------------------------------
    // SAM AV2
    // -------------------------------------------------

    suite.add("SAMKeyEntry AV2 / 192-bit / 2 keys",
                  []()
                  {
                      using Entry = logicalaccess::SAMKeyEntry<
                          logicalaccess::KeyEntryAV2Information, logicalaccess::SETAV2>;
                      testSAMKeyEntryRoundTrip<Entry, logicalaccess::SETAV2>(
                          "AV2", logicalaccess::SAMKeyType::SAM_KEY_AES192);
                  });

    suite.add("SAMKeyEntry AV2 metadata",
        []()
        {
            using Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV2Information, logicalaccess::SETAV2>;
            testMetadataRoundTrip<Entry>("AV2", logicalaccess::SAMKeyType::SAM_KEY_AES192);
        });

    suite.add("SAMKeyEntry AV2 malformed input",
        []()
        {
            using Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV2Information, logicalaccess::SETAV2>;
            testMalformedKST<Entry>("AV2", logicalaccess::SAMKeyType::SAM_KEY_AES192);
        });

    suite.add("SAMKeyEntry AV2 SET API",
                  []()
                  {
                      using Entry = logicalaccess::SAMKeyEntry<
                          logicalaccess::KeyEntryAV2Information, logicalaccess::SETAV2>;

                      testPublicSETAPI<Entry, logicalaccess::SETAV2>("AV2");
                  });

    // -------------------------------------------------
    // SAM AV3
    // -------------------------------------------------

    suite.add("SAMKeyEntry AV3 / 256-bit / 1 key",
                  []()
                  {
                      using Entry = logicalaccess::SAMKeyEntry<
                          logicalaccess::KeyEntryAV3Information, logicalaccess::SETAV3>;

                      testSAMKeyEntryRoundTrip<Entry, logicalaccess::SETAV3>(
                          "AV3", logicalaccess::SAMKeyType::SAM_KEY_AES256);
                  });

    suite.add("SAMKeyEntry AV3 metadata",
        []()
        {
            using Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV3Information, logicalaccess::SETAV3>;
            testMetadataRoundTrip<Entry>("AV3", logicalaccess::SAMKeyType::SAM_KEY_AES256);
        });

    suite.add("SAMKeyEntry AV3 malformed input",
        []()
        {
            using Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV3Information, logicalaccess::SETAV3>;
            testMalformedKST<Entry>("AV3", logicalaccess::SAMKeyType::SAM_KEY_AES256);
        });

    suite.add("SAMKeyEntry AV3 SET API",
                  []()
                  {
                      using Entry = logicalaccess::SAMKeyEntry<
                          logicalaccess::KeyEntryAV3Information, logicalaccess::SETAV3>;

                      testPublicSETAPI<Entry, logicalaccess::SETAV3>("AV3");
                  });

    return suite.run();
}

// =================================================
// Live SAM helpers
// =================================================

template <typename T>
void printSetStruct(const T &set)
{
    const auto *bytes = reinterpret_cast<const unsigned char *>(&set);

    log::taggedField("SET STRUCT", "Struct size", std::to_string(sizeof(T)) + " bytes");
    log::taggedField("SET STRUCT", "Struct bytes", toHex(bytes, sizeof(T), " "));

    for (std::size_t byte = 0; byte < sizeof(T); ++byte)
    {
        for (std::size_t bit = 0; bit < 8; ++bit)
        {
            if ((bytes[byte] & (1U << bit)) != 0)
                log::taggedField("SET STRUCT", "Active field",
                                 "byte " + std::to_string(byte) + ", bit " + std::to_string(bit));
        }
    }
}

// =================================================
// Live SAM key-entry test
// =================================================

struct LiveKeyEntryTestCase
{
    std::uint8_t keyNo;
};

template <typename Entry>
void printVersionSpecificInformation(const Entry &)
{
    // SAM AV1 has no version specific extra KST metadata
}

void printVersionSpecificInformation(const logicalaccess::KeyEntryAV2Information &info)
{
    log::taggedField("AV2 EXTSET", "ExtSET", hexValue(static_cast<unsigned int>(info.ExtSET)));
}

void printVersionSpecificInformation(const logicalaccess::KeyEntryAV3Information &info)
{
    log::taggedField("AV3 EXTSET", "ExtSET", hexValue(static_cast<unsigned int>(info.ExtSET), 4));
    log::taggedField("AV3 EXTSET", "keyNoAEK", hexValue(static_cast<unsigned int>(info.keyNoAEK)));
    log::taggedField("AV3 EXTSET", "keyVerAEK", hexValue(static_cast<unsigned int>(info.keyVerAEK)));
}

void runLiveSAMKeyEntryTest(std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd, std::uint8_t keyNo)
{
    require(static_cast<bool>(samCmd), "SAM command object is null");

    log::taggedField("READ-ONLY", "SAM_GetKeyEntry KeyNo", hexValue(keyNo));

    // =================================================
    // Physical SAM key entry operation is set here
    // =================================================
    
    // getKeyEntry() is read only : no key slot is overwritten
    auto keyEntry = samCmd->getKeyEntry(keyNo);

    require(static_cast<bool>(keyEntry), "SAM_GetKeyEntry returned null.");

    log::taggedField("KEY ENTRY", "Key number", hexValue(static_cast<unsigned int>(keyEntry->getKeyNb())));
    log::taggedField("KEY ENTRY", "Key length", std::to_string(keyEntry->getLength()) + " bytes");
    log::taggedField("KEY ENTRY", "Key count", static_cast<unsigned int>(keyEntry->getKeyNb()));
    log::taggedField("KEY ENTRY", "Key type", hexValue(static_cast<unsigned int>(keyEntry->getKeyType())));

    // -------------------------------------------------
    // KST information
    // -------------------------------------------------

    const auto &info = keyEntry->getKeyEntryInformation();

    log::taggedField("KST INFORMATION", "DF_AID", toHex(info.desfireAid, sizeof(info.desfireAid), " "));
    log::taggedField("KST INFORMATION", "DF_KeyNo", hexValue(static_cast<unsigned int>(info.desfirekeyno)));
    log::taggedField("KST INFORMATION", "KeyNoCEK", hexValue(static_cast<unsigned int>(info.cekno)));
    log::taggedField("KST INFORMATION", "KeyVerCEK", hexValue(static_cast<unsigned int>(info.cekv)));
    log::taggedField("KST INFORMATION", "RefNoKUC", hexValue(static_cast<unsigned int>(info.kuc)));

    // -------------------------------------------------
    // SET raw
    // -------------------------------------------------

    log::taggedField("SET RAW", "SET[0]", hexValue(static_cast<unsigned int>(info.set[0])));
    log::taggedField("SET RAW", "SET[1]", hexValue(static_cast<unsigned int>(info.set[1])));

    // -------------------------------------------------
    // SET decoding
    // -------------------------------------------------

    const auto set = keyEntry->getSETStruct();
    printSetStruct(set);

    // -------------------------------------------------
    // Versions
    // -------------------------------------------------

    log::taggedField("KEY VERSIONS", "Version A", hexValue(static_cast<unsigned int>(info.vera)));
    log::taggedField("KEY VERSIONS", "Version B", hexValue(static_cast<unsigned int>(info.verb)));
    log::taggedField("KEY VERSIONS", "Version C", hexValue(static_cast<unsigned int>(info.verc)));

    // -------------------------------------------------
    // Version specific extra metadata
    // -------------------------------------------------

    printVersionSpecificInformation(info);

    // -------------------------------------------------
    // SET encode/decode round-trip on REAL SAM data
    // -------------------------------------------------

    // Take the SET returned by the real SAM, convert it to the structured representation, and convert it back
    const auto decodedSET = keyEntry->getSETStruct();
    unsigned char encodedSET[2] = {0, 0};

    logicalaccess::samav_detail::encodeSET(decodedSET, encodedSET);
    requireEqual(encodedSET[0], info.set[0], "Real SAM SET byte 0 changed during encode/decode.");
    requireEqual(encodedSET[1], info.set[1], "Real SAM SET byte 1 changed during encode/decode.");

    log::pass("[REAL SAM SET ROUND-TRIP] raw SET -> struct -> raw SET : OK");

    // -------------------------------------------------
    // KST complete serialization
    // -------------------------------------------------

    /*
     * WARNING : serializeKSTKeyEntry() can contain the actual secret key material.
     * The serialization is executed and validated but the key material is never printed.
     * Only the non-secret metadata portion is shown
     */
    const ByteVector serialized = keyEntry->serializeKSTKeyEntry();
    require(!serialized.empty(), "serializeKSTKeyEntry() returned empty data.");

    const std::size_t kstKeyLength   = keyEntry->getLength();
    require(serialized.size() >= kstKeyLength, "Serialized KST entry is shorter than the key material.");

    const std::size_t metadataLength = serialized.size() - kstKeyLength;

    log::taggedField("SERIALIZED KST ENTRY", "Size", std::to_string(serialized.size()) + " bytes");
    log::taggedField("SERIALIZED KST ENTRY", "Key material", std::to_string(kstKeyLength) + " bytes [NOT PRINTED]");
    log::taggedField("SERIALIZED KST ENTRY", "Metadata", std::to_string(metadataLength) + " bytes");
    log::taggedField("SERIALIZED KST ENTRY", "HEX",
                     "[KEY MATERIAL REDACTED] " + toHex(serialized.data() + kstKeyLength, metadataLength, " "));
    log::pass("[SERIALIZED KST ENTRY] serialization : OK");

    // Don't print serialized bytes : they may contain secret key material

    // -------------------------------------------------
    // Complete deserialization round-trip
    // -------------------------------------------------

    // getKeyEntry() returns a concrete SAMKeyEntry internally
    using AV2Entry = logicalaccess::SAMKeyEntry<logicalaccess::KeyEntryAV2Information, logicalaccess::SETAV2>;

    AV2Entry restored;
    restored.deserializeKSTKeyEntry(serialized.data(), serialized.size(), keyEntry->getKeyType());
    requireEqual(restored.getKeyType(), keyEntry->getKeyType(), "Deserialized key type differs from live SAM entry.");
    requireEqual(restored.getKeyNb(), keyEntry->getKeyNb(), "Deserialized key count differs from live SAM entry.");
    requireEqual(restored.getLength(), keyEntry->getLength(), "Deserialized key length differs from live SAM entry.");

    const auto &restoredInfo = restored.getKeyEntryInformation();
    require(std::memcmp(&restoredInfo, &info, sizeof(restoredInfo)) == 0,
            "Deserialized KST metadata differs from live SAM metadata.");

    const auto restoredSET = restored.getSETStruct();

    const unsigned char *restoredBytes = reinterpret_cast<const unsigned char *>(&restoredSET);
    const unsigned char *originalBytes = reinterpret_cast<const unsigned char *>(&set);

    if (std::memcmp(restoredBytes, originalBytes, sizeof(restoredSET)) != 0)
        throw TestFailure("Deserialized SET differs from live SAM SET.");

    // Re-serialize the deserialized object : it must be byte-identical to the original serialization
    const ByteVector reserialized = restored.serializeKSTKeyEntry();

    requireEqual(reserialized, serialized, "Live SAM KST serialization is not byte stable.");

    log::pass("[KST DESERIALIZATION ROUND-TRIP] serialize -> deserialize -> serialize : OK");

    // -------------------------------------------------
    // Metadata-only deserialization
    // -------------------------------------------------

    const std::size_t keyLength = keyEntry->getLength();
    require(serialized.size() > keyLength, "Serialized KST entry contains no metadata");

    AV2Entry metadataOnly;
    metadataOnly.deserializeKSTKeyEntryInformation(serialized.data() + keyLength,
                                                   serialized.size() - keyLength,
                                                   keyEntry->getKeyType());

    const auto &metadataInfo = metadataOnly.getKeyEntryInformation();

    require(std::memcmp(&metadataInfo, &info, sizeof(metadataInfo)) == 0,
            "Metadata only deserialization differs from live SAM metadata.");

    log::pass("[KST METADATA DESERIALIZATION] metadata only deserialization : OK");

    // -------------------------------------------------
    // Final
    // -------------------------------------------------
    log::tagged("SAFETY", "No SAM key writing command was executed.");
}

// =================================================
// Reader session
// =================================================

// =================================================
// SAM session
// =================================================

struct SamSession
{
    std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd;
    std::shared_ptr<logicalaccess::DESFireKey> hostKey;

    void attach(const std::shared_ptr<logicalaccess::Chip> &chip)
    {
        if (!chip)
            throw std::runtime_error("Cannot attach SAM session: chip is null.");

        auto commands = chip->getCommands();
        if (!commands)
            throw std::runtime_error("Chip has no commands object.");

        log::info(std::string("Commands type : ") + typeid(*commands).name());

        samCmd = std::dynamic_pointer_cast<logicalaccess::SAMAV3ISO7816Commands>(commands);
        if (!samCmd)
            throw std::runtime_error("SAMAV3ISO7816Commands not available.");
    }

    void authenticate()
    {
        if (!hostKey)
        {
            hostKey = std::make_shared<logicalaccess::DESFireKey>();
            hostKey->setKeyType(logicalaccess::DF_KEY_AES);

            // Host authentication key supplied to the host-side SAM authentication operation.
            hostKey->setData(logicalaccess::BufferHelper::fromHexString("00000000000000000000000000000000"));
        }

        samCmd->SAMAV2ISO7816Commands::authenticateHost(hostKey, 0x00);
    }
};

// =================================================
// Live SAM suite
// =================================================

/** \brief Phase 2 : read-only key entry checks against the physical SAM (no key is written). */
int runLiveTests(const std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> &samCmd,
                 const std::function<void()> &reauthenticate)
{
    require(static_cast<bool>(samCmd), "Cannot run live tests: SAM command object is null");

    log::section("LIVE SAM READ-ONLY TESTS");
    log::info("Physical SAM is accessed.");
    log::info("No key-writing command is permitted.");

    TestSuite suite("LIVE SAM READ-ONLY SAMKeyEntry");

    if (REAUTH_AFTER_EACH_TEST)
    {
        TestHooks hooks;
        hooks.afterEach = reauthenticate;
        suite.setHooks(hooks);
    }

    for (const std::uint8_t keyNo : LIVE_KEY_SLOTS)
        suite.add("SAM_GetKeyEntry slot " + hexValue(keyNo), [&samCmd, keyNo]() { runLiveSAMKeyEntryTest(samCmd, keyNo); });

    return suite.run();
}

} // namespace

// =================================================
// Main
// =================================================

int main(int, char **)
{
    log::banner("SAMKeyEntry TEST SUITE");

    try
    {
        // Phase 1 : Pure offline tests
        // No reader/SAM/APDU/card required
        if (runOfflineTests() != EXIT_SUCCESS)
        {
            log::error("Offline tests failed : live SAM tests are not executed.");
            return EXIT_FAILURE;
        }

        // Phase 2 : real SAM integration test
        log::blank();

        // The SAM reader is selected by name (LLA_TEST_SAM_READER overrides the default)
        CardSession readerSession(samReaderName(), "SAM_AV3");
        SamSession samSession;

        // Wait for SAM insertion
        readerSession.waitForCard();

        // Attach SAM commands
        samSession.attach(readerSession.chip());

        // Host authentication
        log::tagged("AUTH", "Performing SAM Host Authentication...");

        samSession.authenticate();

        log::ok("SAM host authentication completed.");

        // Optional re-authentication between live tests (no key writing operation occurs here)
        const auto reauthenticate = [&samSession]()
        {
            log::tagged("HOOK", "Re-authenticating SAM...");
            samSession.authenticate();
            log::tagged("HOOK", "SAM authenticated.");
        };

        // Tests on physical SAM
        const int liveResult = runLiveTests(samSession.samCmd, reauthenticate);

        // Removal
        log::blank();
        log::info("Waiting for SAM removal...");

        readerSession.waitForRemoval(3000);

        log::info("SAM removed.");

        return liveResult;
    }
    catch (const std::exception &ex) // NOSONAR - top-level handler : report any failure and exit cleanly
    {
        log::error(std::string("FATAL : ") + ex.what());
        log::tagged("SAFETY", "This test program contains no SAM key-writing command.");

        return EXIT_FAILURE;
    }
}

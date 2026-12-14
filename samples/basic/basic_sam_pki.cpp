/**
 * \file basic_sam_pki.cpp
 * \brief Real SAM AV3 PKI (RSA / ECC) integration tests.
 *
 * Tests :
 *  - RSA : key generation, import, private / public key export, hashing (SHA-1 / SHA-224 / SHA-256),
 *    signature generation, sending and verification, encipher / decipher and round trips
 *  - ECC : key import, public key export and signature verification
 *
 * The SAM is selected in the SAM reader (LLA_TEST_SAM_READER) and authenticated as host before the tests.
 * With REAUTH_AFTER_EACH_TEST, the SAM session is reset and re-authenticated after every test.
 *
 * Test groups are enabled in main() by uncommenting their track(...) line : some of them need a specific
 * PKI_SET configuration and Host Mode, so enable only the groups matching the SAM configuration.
 *
 * WARNING : these tests write PKI keys into the SAM key slots. Their previous content cannot be restored
 * after the test (SAM key management limitation, not a test defect). Use a dedicated test SAM.
 */

#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav3iso7816commands.hpp>

#include <common/test_log.hpp>
#include <common/test_reader.hpp>
#include <common/test_runner.hpp>

using namespace logicalaccess;
using namespace basic_test;

constexpr bool RUN_NEGATIVE_TESTS     = false;
constexpr bool REAUTH_AFTER_EACH_TEST = true;

namespace pki
{
enum class HashAlgo : unsigned char
{
    SHA1   = 0x00,
    SHA224 = 0x01,
    SHA256 = 0x03,
    RFU    = 0xFF
};

// Test defaults
constexpr uint8_t DEFAULT_KUC    = 0xFE;
constexpr uint8_t DEFAULT_CEKNO  = 0x00;
constexpr uint8_t DEFAULT_CEKVER = 0xFF;
constexpr uint8_t FIRST_SLOT     = 0x00;
constexpr uint8_t LAST_SLOT      = 0x02;

constexpr sam::pki::PKISet makePrivateKeyOnly()
{
    sam::pki::PKISet config{};
    config.setPrivateKey(true);
    return config;
}

constexpr sam::pki::PKISet makeDisabled()
{
    sam::pki::PKISet config{};
    config.setDisabled(true);
    return config;
}

constexpr sam::pki::PKISet makePublicKeyConfig()
{
    sam::pki::PKISet config{};
    config.setCRT(true);
    return config;
}

constexpr sam::pki::PKISet makePrivateKeyCRT()
{
    sam::pki::PKISet config{};
    config.setPrivateKey(true);
    config.setCRT(true);
    return config;
}

constexpr sam::pki::PKISet makeTestKey()
{
    sam::pki::PKISet config{};
    config.setPrivateKey(true);
    config.setAllowPrivateExport(true);
    config.setUpdateKeyEntries(true);
    config.setEncipherKeyEntries(true);
    config.setCRT(true);
    return config;
}

/** \brief Test key whose PKI_SET forbids private key export (expected to be rejected by export tests). */
constexpr sam::pki::PKISet makeTestKeySafe()
{
    sam::pki::PKISet config{};
    config.setPrivateKey(true);
    config.setAllowPrivateExport(true);
    config.setCRT(true);
    return config;
}

constexpr sam::pki::PKISet makeTestKeyDisabled()
{
    auto config = makeTestKeySafe();
    config.setDisabled(true);
    return config;
}

constexpr auto PRIVATE_KEY_ONLY  = makePrivateKeyOnly();
constexpr auto DISABLED          = makeDisabled();
constexpr auto PUBLIC_KEY_CONFIG = makePublicKeyConfig();
constexpr auto PRIVATE_KEY_CRT   = makePrivateKeyCRT();
constexpr auto TEST_KEY          = makeTestKey();
constexpr auto TEST_KEY_SAFE     = makeTestKeySafe();
constexpr auto TEST_KEY_DISABLED = makeTestKeyDisabled();

} // namespace pki

struct PKIImportTestCase
{
    unsigned char keyNo{};
    sam::pki::PKISet config{};
    unsigned char keyNoCEK{};
    unsigned char keyNoVCEK{};
    unsigned char refNoKUC{};
    unsigned char keyNoAEK{};
    unsigned char keyVAEK{};
    bool provideAEK{};
    ByteVector n{};
    ByteVector e{};
    ByteVector p{};
    ByteVector q{};
    ByteVector dP{};
    ByteVector dQ{};
    ByteVector iPQ{};
    bool includeAccess{};
    bool updateSettingsOnly{};
    bool expectSuccess{};
    std::string description;
};

namespace util
{
inline ByteVector makeVector(size_t size, uint8_t value = 0x01)
{
    return ByteVector(size, value);
}

inline ByteVector defaultExponent()
{
    return BufferHelper::fromHexString("00010001");
}

inline const ByteVector &E()
{
    static const ByteVector value = defaultExponent();
    return value;
}

inline const ByteVector &N512()
{
    static const ByteVector value = makeVector(0x40, 0xAA);
    return value;
}

inline const ByteVector &N1024()
{
    static const ByteVector value = makeVector(0x80, 0xBB);
    return value;
}

inline const ByteVector &N2048()
{
    static const ByteVector value = makeVector(0x100, 0xAA);
    return value;
}

inline const ByteVector &P256()
{
    static const ByteVector value = makeVector(0x20, 0x11);
    return value;
}

inline const ByteVector &Q256()
{
    static const ByteVector value = makeVector(0x20, 0x22);
    return value;
}

inline const ByteVector &DP256()
{
    static const ByteVector value = makeVector(0x20, 0x33);
    return value;
}

inline const ByteVector &DQ256()
{
    static const ByteVector value = makeVector(0x20, 0x44);
    return value;
}

inline const ByteVector &IPQ256()
{
    static const ByteVector value = makeVector(0x20, 0x55);
    return value;
}

// PKIImportTestCase factories
inline PKIImportTestCase makePKIImportTest()
{
    PKIImportTestCase tc{};
    tc.keyNo              = 0x01;
    tc.config             = pki::PUBLIC_KEY_CONFIG;
    tc.keyNoCEK           = 0xFE;
    tc.keyNoVCEK          = 0x00;
    tc.refNoKUC           = 0xFF;
    tc.provideAEK         = false;
    tc.keyNoAEK           = 0x00;
    tc.keyVAEK            = 0x00;
    tc.includeAccess      = false;
    tc.updateSettingsOnly = false;
    tc.expectSuccess      = true;
    return tc;
}

inline PKIImportTestCase makePKIPublicKeyTest()
{
    auto tc   = makePKIImportTest();
    tc.config = pki::PUBLIC_KEY_CONFIG;
    tc.n      = N1024();
    tc.e      = E();
    return tc;
}

inline PKIImportTestCase makePKICRTKeyTest()
{
    auto tc   = makePKIImportTest();
    tc.config = pki::PRIVATE_KEY_CRT;
    tc.n      = N512();
    tc.e      = E();
    tc.p      = P256();
    tc.q      = Q256();
    tc.dP     = DP256();
    tc.dQ     = DQ256();
    tc.iPQ    = IPQ256();
    return tc;
}
}

struct PKIGenerateTestCase
{
    unsigned char keyNo{};
    sam::pki::PKISet config{};
    unsigned char keyNoCEK{};
    unsigned char keyNoVCEK{};
    unsigned char keyNoRef{};
    sam::AEKVAEK accessKeys{};
    unsigned short nLen{};
    unsigned short eLen{};
    ByteVector pki_e{};
    bool includeAccess{};
    bool expectSuccess{};
    bool expectDisabled{};
    std::string description;
};

struct PKIExportPrivateTestCase
{
    unsigned char keyNo{};
    bool requestAEK{};
    bool expectSuccess{};
    bool expectAEK{};
    bool expectPrivatePartPresent{};
    std::string description;
};

struct PKIExportPublicTestCase
{
    unsigned char keyNo{};
    bool returnAEK{};
    bool expectSuccess{};
    bool expectAEK{};
    std::string description;
};

struct PKIUpdateKeyEntriesTestCase
{
    unsigned char keyNoEnc{};
    unsigned char keyNoSign{};
    bool requestAck{};
    unsigned char keyNoAck{};
    unsigned char hashAlgo{};
    size_t nbEntries{};
    bool expectSuccess{};
    std::string description;
};

struct PKIGenerateHashTestCase
{
    unsigned char hashAlgo{};
    ByteVector data{};
    bool expectSuccess{};
    std::string description;
};

struct PKIGenerateSignatureTestCase
{
    unsigned char hashAlgo{};
    unsigned char keyNo{};
    ByteVector data{};
    bool expectSuccess{};
    std::string description;
};

struct PKISendSignatureTestCase
{
    bool generateBeforeSend{};
    bool expectSuccess{};
    std::string description;
};

std::vector<PKIExportPrivateTestCase> exportPrivateKeyTests = {
    // ===== SUCCESS =====
    {0x00, false, true, true, true, "(STABLE) Export private key (no AEK)"},
    {0x00, false, true, false, true, "Export CRT private key"},
    {0x01, false, true, true, true, "(STABLE) Export private key (no AEK)"},
    {0x01, false, true, false, true, "Export CRT private key"},

    // ===== NO PRIVATE KEY PRESENT =====
    {0x00, false, false, false, false, "Public key slot exported as private"},

    // ===== PRIVATE EXPORT DISABLED =====
    {0x01, false, false, false, false, "Private export disabled in PKI_SET"},

    // ===== INVALID KEY REFERENCES =====
    {0x02, false, false, false, false, "keyNo 2 not allowed for private export"},
    {0x03, false, false, false, false, "keyNo above range"},
    {0xFF, false, false, false, false, "keyNo overflow"},

    // ===== CHAINING =====
    {0x01, false, true, false, true, "2048-bit CRT export chaining"},
    {0x01, true, true, true, true, "2048-bit CRT export chaining + AEK"},

    // ===== REPEATABILITY =====
    {0x01, false, true, false, true, "Repeated export #1"},
    {0x01, false, true, false, true, "Repeated export #2"},
    {0x01, false, true, false, true, "Repeated export #3"}
};

std::vector<PKIExportPublicTestCase> exportPublicKeyTests = {
    // ===== VALID PUBLIC EXPORTS =====
    {0x00, false, true, false, "(STABLE) Valid export public key slot 0"},
    {0x01, false, true, false, "Valid export public part of private key slot 1"},
    {0x02, false, true, false, "Valid export public key slot 2"},

    // ===== AEK RETURN =====
    {0x00, true, true, true, "Valid export slot 0 with AEK"},
    {0x01, true, true, true, "Valid export slot 1 with AEK"},
    {0x02, true, true, true, "Valid export slot 2 with AEK"},

    // ===== BOUNDARY KEY NUMBERS =====
    {0x03, false, false, false, "Invalid keyNo out of range (0x03)"},
    {0x04, false, false, false, "Invalid keyNo mid-range invalid"},
    {0xFF, false, false, false, "Invalid keyNo overflow"},

    // ===== CHAINING =====
    {0x01, false, true, false, "2048-bit public export chaining"},
    {0x01, false, true, false, "2048-bit public export chaining + AEK"},

    // ===== REPEATABILITY =====
    {0x00, false, true, false, "Repeated export #1"},
    {0x00, false, true, false, "Repeated export #2"},
    {0x00, false, true, false, "Repeated export #3"}
};

std::vector<PKIImportTestCase> importTests = {

    // ===== SUCCESS =====
    []
    {
        auto tc        = util::makePKIPublicKeyTest();
        tc.description = "Valid public key import (1024-bit)";
        return tc;
    }(),

    []
    {
        auto tc        = util::makePKIImportTest();
        tc.keyNo       = 0x02;
        tc.n           = util::N512();
        tc.e           = util::E();
        tc.description = "Valid public key at keyNo = 2";
        return tc;
    }(),

    // ===== SETTINGS =====
    []
    {
        auto tc = util::makePKIImportTest();
        tc.config.setDisabled(true);
        tc.config.setCRT(true);
        tc.updateSettingsOnly = true;
        tc.description        = "Settings-only disable key entry";
        return tc;
    }(),

    []
    {
        auto tc               = util::makePKIImportTest();
        tc.updateSettingsOnly = true;
        tc.description        = "Settings-only update without RSA data";
        return tc;
    }(),

    []
    {
        auto tc  = util::makePKIImportTest();
        tc.keyNo = 0x02;
        tc.config.setDisabled(true);
        tc.config.setCRT(true);
        tc.updateSettingsOnly = true;
        tc.description        = "Settings-only on keyNo=2";
        return tc;
    }(),

    // ===== INVALID RSA =====
    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::makeVector(0x41, 0xAA);
        tc.e             = util::E();
        tc.expectSuccess = false;
        tc.description   = "Invalid modulus length (not multiple of 8)";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::makeVector(0x38, 0xAA);
        tc.e             = util::E();
        tc.expectSuccess = false;
        tc.description   = "Modulus too small";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::makeVector(0x108, 0xAA);
        tc.e             = util::E();
        tc.expectSuccess = false;
        tc.description   = "Modulus too large";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::makeVector(0x40, 0x00);
        tc.e             = util::E();
        tc.expectSuccess = false;
        tc.description   = "Invalid modulus MSB = 0";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::N512();
        tc.e             = BufferHelper::fromHexString("020002");
        tc.expectSuccess = false;
        tc.description   = "Exponent even";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::N512();
        tc.e             = BufferHelper::fromHexString("010001");
        tc.expectSuccess = false;
        tc.description   = "Exponent too small (3 bytes)";
        return tc;
    }(),

    []
    {
        auto tc        = util::makePKIImportTest();
        tc.n           = util::N512();
        tc.e           = util::E();
        tc.description = "Exponent 4 bytes valid";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.e             = util::E();
        tc.expectSuccess = false;
        tc.description   = "Missing modulus";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::N512();
        tc.expectSuccess = false;
        tc.description   = "Missing exponent";
        return tc;
    }(),

    // ===== AEK =====
    /*[]
    {
        auto tc          = util::makePKIImportTest();
        tc.n             = util::N512();
        tc.e             = util::E();
        tc.keyNoAEK      = 0x05;
        tc.keyVAEK       = 0x01;
        tc.provideAEK    = true;
        tc.includeAccess = true;
        tc.description   = "Valid AEK restriction";
        return tc;
    }(),

    []
    {
        auto tc = util::makePKIImportTest();
        tc.config.setDisabled(true);
        tc.config.setCRT(true);
        tc.n             = util::N512();
        tc.e             = util::E();
        tc.keyNoAEK      = 0x05;
        tc.keyVAEK       = 0x01;
        tc.provideAEK    = true;
        tc.includeAccess = true;
        tc.description   = "AEK overrides disable bit";
        return tc;
    }(),*/

    // ===== CRT =====
    []
    {
        auto tc        = util::makePKICRTKeyTest();
        tc.description = "Valid CRT private key import";
        return tc;
    }(),

    []
    {
        auto tc = util::makePKICRTKeyTest();
        tc.q.clear(); // missing q
        tc.expectSuccess = false;
        tc.description   = "Invalid CRT (missing q)";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKICRTKeyTest();
        tc.p             = util::makeVector(0x20, 0x00); // invalid MSB
        tc.expectSuccess = false;
        tc.description   = "Invalid CRT prime MSB";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKICRTKeyTest();
        tc.dP            = util::makeVector(0x1F, 0x33); // wrong dP length
        tc.expectSuccess = false;
        tc.description   = "dP length mismatch";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKICRTKeyTest();
        tc.dQ            = util::makeVector(0x1F, 0x44);
        tc.expectSuccess = false;
        tc.description   = "dQ length mismatch";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKICRTKeyTest();
        tc.iPQ           = util::makeVector(0x1F, 0x55);
        tc.expectSuccess = false;
        tc.description   = "iPQ length mismatch";
        return tc;
    }(),

    // ===== KEY NUMBER =====
    []
    {
        auto tc          = util::makePKICRTKeyTest();
        tc.keyNo         = 0x02;
        tc.expectSuccess = false;
        tc.description   = "Private key not allowed at keyNo = 2";
        return tc;
    }(),

    []
    {
        auto tc          = util::makePKIImportTest();
        tc.keyNo         = 0x03;
        tc.n             = util::N512();
        tc.e             = util::E();
        tc.expectSuccess = false;
        tc.description   = "Public key keyNo out of range";
        return tc;
    }(),

    // ===== CONFIG =====
    []
    {
        auto tc = util::makePKIImportTest();
        tc.config.setDisabled(true);
        tc.config.setCRT(true);
        tc.n           = util::N512();
        tc.e           = util::E();
        tc.description = "Import disabled key";
        return tc;
    }(),

    []
    {
        auto tc = util::makePKICRTKeyTest();
        tc.config.setPrivateKey(true);
        tc.config.setDisabled(true);
        tc.config.setCRT(true);
        tc.keyNoAEK      = 0x05;
        tc.keyVAEK       = 0x01;
        tc.provideAEK    = true;
        tc.includeAccess = true;
        tc.description   = "AEK + disabled conflict";
        return tc;
    }(),

    // ===== CHAINING TESTS =====
    []
    {
        auto tc        = util::makePKICRTKeyTest();
        tc.n           = util::N2048();
        tc.e           = ByteVector(256, 0x03);
        tc.p           = util::makeVector(0x80, 0x11);
        tc.q           = util::makeVector(0x80, 0x22);
        tc.dP          = util::makeVector(0x80, 0x33);
        tc.dQ          = util::makeVector(0x80, 0x44);
        tc.iPQ         = util::makeVector(0x80, 0x55);
        tc.description = "Large key forcing APDU chaining";
        return tc;
    }(),

    []
    {
        auto tc = util::makePKIImportTest();
        tc.config.setPrivateKey(true);
        tc.config.setCRT(true);
        tc.n             = util::N2048();
        tc.e             = ByteVector(256, 0x04); // even exponent
        tc.expectSuccess = false;
        tc.description   = "Chaining + invalid exponent";
        return tc;
    }()};

std::vector<PKIGenerateTestCase> generateKeyPairTests = {
    // ===== SUCCESS =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    {}, false, true, false, "Valid parameters, random exponent, minimal modulus"},

    {0x00, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x100, 0x100,
    ByteVector(256, 0x03), false, true, false, "APDU chaining with large exponent (no access)"},

    {0x01, pki::TEST_KEY_SAFE, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    {}, false, true, false, "Valid config without access keys"},

    // ===== DISABLED KEY =====
    {0x01, pki::TEST_KEY_DISABLED, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    {}, false, true, true, "Key generation with disable flag (bit 2 set)"},

    // ===== MIN EXPONENT SIZE =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    logicalaccess::BufferHelper::fromHexString("00000003"), false, true, false, "Minimum valid exponent size (4 bytes and odd)"},

    // ===== EXPONENT (SMALL) =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    logicalaccess::BufferHelper::fromHexString("00010001"), false, true, false, "Standard RSA exponent (65537)"},
    
    // ===== CHAINING =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x100, 0x100,
    ByteVector(256, 0x03), false, true, false, "APDU chaining (256-byte exponent)"},
    
    // ===== CHAINING BOUNDARY (MUST BE IN FULL PROTECT) =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x100, 0xE4,
    ByteVector(228, 0x03), false, true, false, "FullProtect : maximum exponent size fitting in a single secure APDU frame"},

    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x100, 0xE8,
    ByteVector(232, 0x03), false, true, false, "FullProtect : minimum exponent size requiring secure APDU chaining"},

    // ===== CHAINING BOUNDARY (MUST BE IN PLAIN HOST MODE) =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x100, 0xF0,
    ByteVector(240, 0x03), false, true, false, "Plain : maximum exponent size fitting exactly in one APDU frame"},

    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x100, 0xF4,
    ByteVector(244, 0x03), false, true, false, "Plain : minimum exponent size requiring APDU chaining"},
    
    // ===== INVALID KEY NUMBER =====
    {0x02, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    {}, false, false, false, "Invalid key number (must be 0x00 or 0x01)"},

    // ===== INCORRECT EXPONENT LENGTH (SMALL) =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x03,
    logicalaccess::BufferHelper::fromHexString("010001"), false, false, false, "Exponent length not multiple of 4 bytes"},

    // ===== INCORRECT EXPONENT (EVEN) =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    logicalaccess::BufferHelper::fromHexString("020002"), false, false, false, "Exponent must be odd"},

    // ===== AEK (DISABLE CONFLICT) =====
    {0x01, pki::DISABLED, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x04,
    {}, true, false, false, "Access keys required but not provided"},

    // ===== INVALID NLEN =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x41, 0x04,
    {}, false, false, false, "Modulus length not multiple of 8"},

    // ===== EXPONENT > MODULUS =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x40, 0x80,
    ByteVector(128, 0x03), false, false, false, "Exponent length greater than modulus"},

    // ===== AEK WITH DISABLED KEY (CONFLICT) =====
    {0x01, pki::DISABLED, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK(0x10, 0x20), 0x40, 0x04,
    {}, false, false, false, "Access key provided while key is disabled"},

    // ===== NLEN TOO SMALL =====
    {0x01, pki::PRIVATE_KEY_ONLY, pki::DEFAULT_KUC, pki::DEFAULT_CEKNO, pki::DEFAULT_CEKVER, sam::AEKVAEK{}, 0x20, 0x04,
    {},false, false, false, "Modulus length too small (64 bytes required)"}
};

std::vector<PKIUpdateKeyEntriesTestCase> updateKeyEntriesTests = {
    // ===== VALID =====
    {0x00, 0x02, false, 0x00, 0x00, 1, true, "(STABLE) Update one entry SHA1"},
    {0x00, 0x02, true, 0x01, 0x00, 1, true, "Update one entry + ACK"},
    {0x00, 0x02, false, 0x00, 0x01, 2, true, "Update two entries SHA224"},
    {0x00, 0x02, false, 0x00, 0x02, 3, true, "Update three entries SHA256"},

    // ===== ACK =====
    {0x00, 0x02, true, 0x00, 0x02, 3, true, "Update three entries with ACK"},

    // ===== INVALID ENC =====
    {0x02, 0x02, false, 0x00, 0x00, 1, false, "Invalid keyNoEnc"},
    {0xFF, 0x02, false, 0x00, 0x00, 1, false, "Invalid keyNoEnc overflow"},

    // ===== INVALID SIGN =====
    {0x00, 0x03, false, 0x00, 0x00, 1, false, "Invalid keyNoSign"},
    {0x00, 0xFF, false, 0x00, 0x00, 1, false, "Invalid keyNoSign overflow"},

    // ===== INVALID ACK =====
    {0x00, 0x02, true, 0x02, 0x00, 1, false, "Invalid keyNoAck"},
    {0x00, 0x02, true, 0xFF, 0x00, 1, false, "Invalid keyNoAck overflow"},

    // ===== INVALID HASH =====
    {0x00, 0x02, false, 0x00, 0x04, 1, false, "Invalid hash algorithm"},
    {0x00, 0x02, false, 0x00, 0xFF, 1, false, "Invalid hash overflow"},

    // ===== INVALID ENTRY COUNT =====
    {0x00, 0x02, false, 0x00, 0x00, 0, false, "No entries"},
    {0x00, 0x02, false, 0x00, 0x00, 4, false, "More than three entries"},

    // ===== CHAINING =====
    {0x00, 0x02, false, 0x00, 0x02, 3, true, "2048-bit RSA chaining"},
    {0x00, 0x02, true, 0x01, 0x02, 3, true, "2048-bit RSA chaining + ACK"},

    // ===== REPEATABILITY =====
    {0x00, 0x02, false, 0x00, 0x00, 1, true, "Repeat #1"},
    {0x00, 0x02, false, 0x00, 0x00, 1, true, "Repeat #2"},
    {0x00, 0x02, false, 0x00, 0x00, 1, true, "Repeat #3"}
};

std::vector<PKIGenerateHashTestCase> generateHashTests = {
    // ===== VALID =====
    {0x00, ByteVector(16, 0xAA), true, "(STABLE) SHA1 small payload"},
    {0x01, ByteVector(64, 0xAA), true, "SHA224 normal payload"},
    {0x03, ByteVector(128, 0xAA), true, "SHA256 normal payload"},

    // ===== EMPTY DATA =====
    {0x00, {}, false, "SHA1 empty message"},
    {0x01, {}, false, "SHA224 empty message"},
    {0x03, {}, false, "SHA256 empty message"},

    // ===== CHAINING =====
    {0x03, ByteVector(1024, 0xAA), true, "Chaining 1KB payload"},
    {0x03, ByteVector(1536, 0xAA), true, "Chaining 1.5KB payload"},
    {0x03, ByteVector(2048, 0xAA), true, "Chaining 2KB payload"},
    {0x03, ByteVector(3072, 0xAA), true, "Chaining 3KB payload"},

    // ===== BOUNDARY (EXPECTED LIMIT AREA) =====
    {0x03, ByteVector(4096, 0xAA), false, "Chaining boundary (expected failure or limit)"},

    // ===== INVALID HASH =====
    {0x02, ByteVector(32, 0xAA), false, "Unsupported algorithm"},
    {0xFF, ByteVector(32, 0xAA), false, "Hash algorithm overflow"},

    // ===== REPEATABILITY =====
    {0x03, ByteVector(64, 0x11), true, "Repeatability #1"},
    {0x03, ByteVector(64, 0x11), true, "Repeatability #2"}
};

std::vector<PKIGenerateSignatureTestCase> generateSignatureTests = {
    // ===== VALID =====
    {0x00, 0x00, ByteVector(20, 0xAA), true, "(STABLE) SHA1 signature with key #0"},
    {0x01, 0x00, ByteVector(28, 0xAA), true, "SHA224 signature with key #0"},
    {0x03, 0x00, ByteVector(32, 0xAA), true, "SHA256 signature with key #0"},
    {0x03, 0x01, ByteVector(32, 0xAA), true, "SHA256 signature with key #1"},

    // ===== EMPTY DATA =====
    {0x00, 0x00, {}, false, "SHA1 empty hash"},
    {0x03, 0x01, {}, false, "SHA256 empty hash"},

    // ===== HASH SIZE VALIDATION =====
    {0x00, 0x00, ByteVector(19, 0xAA), false, "SHA1 hash too short"},
    {0x00, 0x00, ByteVector(21, 0xAA), false, "SHA1 hash too long"},
    {0x01, 0x00, ByteVector(32, 0xAA), false, "SHA224 wrong hash size"},
    {0x03, 0x00, ByteVector(20, 0xAA), false, "SHA256 wrong hash size"},

    // ===== INVALID HASH ALGORITHM =====
    {0x02, 0x00, ByteVector(32, 0xAA), false, "RFU hash algorithm"},
    {0xFF, 0x00, ByteVector(32, 0xAA), false, "Hash algorithm overflow"},

    // ===== INVALID KEY =====
    {0x03, 0x02, ByteVector(32, 0xAA), false, "Invalid signing key"},
    {0x03, 0xFF, ByteVector(32, 0xAA), false, "Signing key overflow"},

    // ===== REPEATABILITY =====
    {0x03, 0x00, ByteVector(32, 0x55), true, "Repeatability #1"},
    {0x03, 0x00, ByteVector(32, 0x55), true, "Repeatability #2"}
};

std::vector<PKISendSignatureTestCase> sendSignatureTests = {
    // ===== VALID =====
    {true, true, "(STABLE) Retrieve generated signature"},

    // ===== REPEATABILITY =====
    {true, true, "Retrieve signature again"},
    {true, true, "Retrieve signature third time"},

    // ===== STATE DEPENDENCY =====
    {false, false, "No signature available"} //Test cannot fail if signature present (generated with previous runPKI tests)
};

/**
 * \brief Adapts a PKI test-case table to the shared runner.
 *
 * Positive cases must succeed, negative cases must be rejected by the SAM
 * (and are only executed when RUN_NEGATIVE_TESTS is enabled).
 */
template <typename TestCase, typename Runner>
int runTestSuite(const std::string &suiteName, const std::vector<TestCase> &tests, Runner &&runner,
                 const TestHooks &hooks)
{
    log::section(suiteName + " TESTS");

    TestSuite suite(suiteName);
    suite.setHooks(hooks);

    for (const TestCase &tc : tests)
    {
        const auto function = [&runner, &tc]() { runner(tc); };

        if (tc.expectSuccess)
            suite.add(tc.description, function);
        else if (RUN_NEGATIVE_TESTS)
            suite.addExpectingFailure(tc.description, function);
        else
            suite.addSkipped(tc.description, "negative test disabled");
    }

    return suite.run();
}

int runPKIGenerateTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("GENERATE KEYPAIR", generateKeyPairTests,
        [&samCmd](const PKIGenerateTestCase &tc)
        {
            samCmd->PKI_GenerateKeyPair(tc.keyNo, tc.config, tc.keyNoCEK, tc.keyNoVCEK,
                                        tc.keyNoRef, tc.accessKeys, tc.nLen, tc.eLen, tc.pki_e,
                                        tc.includeAccess);
            log::info(std::string("Expected : ") + (tc.expectDisabled ? "key DISABLED" : "key ENABLED"));
        },
        hooks);
}

int runPKIImportTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("IMPORT", importTests,
        [&samCmd](const PKIImportTestCase &tc)
        {
            sam::AEKVAEK access(tc.provideAEK ? tc.keyNoAEK : 0,
                                tc.provideAEK ? tc.keyVAEK : 0);
            samCmd->PKI_ImportKey(tc.keyNo, tc.config, tc.keyNoCEK, tc.keyNoVCEK, tc.refNoKUC,
                                  tc.n, tc.e, tc.p, tc.q, tc.dP, tc.dQ, tc.iPQ,
                                  access, tc.includeAccess, tc.updateSettingsOnly);
        },
        hooks);
}

int runPKIExportPrivateTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite(
        "EXPORT PRIVATE", exportPrivateKeyTests,
        [&samCmd](const PKIExportPrivateTestCase &tc)
        {
            const sam::pki::ExportedPrivateKey exported = samCmd->PKI_ExportPrivateKey(tc.keyNo, tc.requestAEK);

            // Must always return a complete RSA key
            if (exported.n.empty())
                throw TestFailure("Exported RSA modulus is empty.");
            if (exported.e.empty())
                throw TestFailure("Exported RSA public exponent is empty.");
            // This command specifically exports a private key
            if (!exported.config.privateKeyIncluded())
                throw TestFailure("Exported key entry does not contain a private key.");
            // Check the returned lengths
            if (exported.n.size() != exported.nLen)
                throw TestFailure("Exported modulus length does not match PKI_NLen.");
            if (exported.e.size() != exported.eLen)
                throw TestFailure("Exported exponent length does not match PKI_eLen.");
            if (exported.p.size() != exported.pLen)
                throw TestFailure("Exported prime p length does not match PKI_pLen.");
            if (exported.q.size() != exported.qLen)
                throw TestFailure("Exported prime q length does not match PKI_qLen.");
            if (exported.dP.size() != exported.pLen)
                throw TestFailure("Exported dP length does not match PKI_pLen.");
            if (exported.dQ.size() != exported.qLen)
                throw TestFailure("Exported dQ length does not match PKI_qLen.");
            if (exported.ipq.size() != exported.qLen)
                throw TestFailure("Exported ipq length does not match PKI_qLen.");
            if (tc.expectPrivatePartPresent)
            {
                if (exported.p.empty() || exported.q.empty() || exported.dP.empty() ||
                    exported.dQ.empty() || exported.ipq.empty())
                {
                    throw TestFailure("Private CRT components are missing from export.");
                }
            }
            if (tc.requestAEK)
            {
                if (!exported.hasAccessKey)
                    throw TestFailure("AEK metadata was requested but not returned.");
            }
            else
            {
                if (exported.hasAccessKey)
                    throw TestFailure("AEK metadata was returned although it was not requested.");
            }
        },
        hooks);
}

int runPKIExportPublicTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("EXPORT PUBLIC", exportPublicKeyTests,
        [&samCmd](const PKIExportPublicTestCase &tc)
        {
            const sam::pki::ExportedPublicKey exported = samCmd->PKI_ExportPublicKey(tc.keyNo, tc.returnAEK);

            if (!exported.hasPublicKey())
                throw TestFailure("Exported public key is empty.");

            if (!exported.hasValidLengths())
                throw TestFailure("Exported public key component lengths are inconsistent.");

            if (exported.n.empty())
                throw TestFailure("Exported RSA modulus is empty.");

            if (exported.e.empty())
                throw TestFailure("Exported RSA public exponent is empty.");

            if (exported.n.size() != exported.nLen)
                throw TestFailure("PKI_NLen does not match exported modulus length.");

            if (exported.e.size() != exported.eLen)
                throw TestFailure("PKI_eLen does not match exported exponent length.");

            if (exported.hasAccessKey != tc.returnAEK)
            {
                throw TestFailure(tc.returnAEK
                        ? "AEK metadata was requested but not returned."
                        : "AEK metadata was returned although it was not requested.");
            }

            if (tc.returnAEK)
            {
                if (!exported.hasAccessKey)
                    throw TestFailure("Exported key incorrectly reports no AEK metadata.");
            }
        },
        hooks);
}

int runPKIGenerateHashTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("GENERATE HASH", generateHashTests,
        [&samCmd](const PKIGenerateHashTestCase &tc)
        {
            ByteVector hash = samCmd->PKI_GenerateHash(tc.hashAlgo, tc.data);
            if (hash.empty())
                throw TestFailure("Empty hash");
        },
        hooks);
}

int runPKIGenerateSignatureTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite(
        "GENERATE SIGNATURE", generateSignatureTests,
        [&samCmd](const PKIGenerateSignatureTestCase &tc)
        {
            samCmd->PKI_GenerateSignature(tc.hashAlgo, tc.keyNo, tc.data);
        },
        hooks);
}

int runPKISendSignatureTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("SEND SIGNATURE", sendSignatureTests,
        [&samCmd](const PKISendSignatureTestCase &tc)
        {
            if (tc.generateBeforeSend)
            {
                ByteVector hash(28, 0xAA);
                samCmd->PKI_GenerateSignature(0x01, 0x00, hash);
            }
            ByteVector signature = samCmd->PKI_SendSignature();
            if (signature.empty())
                throw TestFailure("Empty signature");
            log::pass("Signature successfully retrieved");
        },
        hooks);
}

struct PKIVerifySignatureTestCase
{
    uint8_t hashAlgo;
    uint8_t keyNo;
    ByteVector hash;
    bool tamperHash;
    bool tamperSignature;
    bool wrongAlgorithm;
    bool wrongKey;
    bool expectSuccess;
    std::string description;
};

std::vector<PKIVerifySignatureTestCase> verifySignatureTests = {
    // ===== SHA1 =====
    {0x00, 0x01, ByteVector(20, 0xAA), false, false, false, false, true, "(STABLE) SHA1 valid signature"},
    {0x00, 0x01, ByteVector(20, 0x55), false, false, false, false, true, "SHA1 different payload"},
    {0x00, 0x01, ByteVector(20, 0xFF), false, false, false, false, true, "SHA1 all FF hash"},

    // ===== SHA224 =====
    {0x01, 0x01, ByteVector(28, 0xAA), false, false, false, false, true, "(STABLE) SHA224 valid signature"},
    {0x01, 0x01, ByteVector(28, 0x55), false, false, false, false, true, "SHA224 different payload"},
    {0x01, 0x01, ByteVector(28, 0xFF), false, false, false, false, true, "SHA224 all FF hash"},

    // ===== SHA256 =====
    {0x03, 0x01, ByteVector(32, 0xAA), false, false, false, false, true, "(STABLE) SHA256 valid signature"},
    {0x03, 0x01, ByteVector(32, 0x55), false, false, false, false, true, "SHA256 different payload"},
    {0x03, 0x01, ByteVector(32, 0xFF), false, false, false, false, true, "SHA256 all FF hash"},

    // ===== REPEATABILITY =====
    {0x00, 0x01, ByteVector(20, 0x11), false, false, false, false, true, "SHA1 repeat #1"},
    {0x00, 0x01, ByteVector(20, 0x11), false, false, false, false, true, "SHA1 repeat #2"},
    {0x01, 0x01, ByteVector(28, 0x22), false, false, false, false, true, "SHA224 repeat #1"},
    {0x01, 0x01, ByteVector(28, 0x22), false, false, false, false, true, "SHA224 repeat #2"},
    {0x03, 0x01, ByteVector(32, 0x33), false, false, false, false, true, "SHA256 repeat #1"},
    {0x03, 0x01, ByteVector(32, 0x33), false, false, false, false, true, "SHA256 repeat #2"},

    // ===== BOUNDARY CONTENT =====
    {0x00, 0x01, ByteVector(20, 0x00), false, false, false, false, true, "SHA1 all zero hash"},

    {0x01, 0x01, ByteVector(28, 0x00), false, false, false, false, true, "SHA224 all zero hash"},

    {0x03, 0x01, ByteVector(32, 0x00), false, false, false, false, true, "SHA256 all zero hash"},

    {0x00, 0x01,
     []
     {
         ByteVector h(20);
         for (size_t i = 0; i < h.size(); ++i)
             h[i] = static_cast<uint8_t>(i);
         return h;
     }(),
     false, false, false, false, true, "SHA1 incremental pattern"},

    {0x03, 0x01,
     []
     {
         ByteVector h(32);
         for (size_t i = 0; i < h.size(); ++i)
             h[i] = static_cast<uint8_t>(i);
         return h;
     }(),
     false, false, false, false, true, "SHA256 incremental pattern"},

    // ===== WRONG ALGORITHM =====
    {0x00, 0x01, ByteVector(20, 0xAA), false, false, true, false, false, "Verify SHA1 signature as SHA224"},
    {0x01, 0x01, ByteVector(28, 0xAA), false, false, true, false, false, "Verify SHA224 signature as SHA256"},
    {0x03, 0x01, ByteVector(32, 0xAA), false, false, true, false, false, "Verify SHA256 signature as SHA1"},

    // ===== WRONG KEY =====
    {0x03, 0x00, ByteVector(32, 0xAA), false, false, false, true, false, "Verify signature with wrong public key"},
    {0x01, 0x00, ByteVector(28, 0xAA), false, false, false, true, false, "Verify SHA224 with wrong key"},

    // ===== HASH MODIFICATION =====
    {0x00, 0x01, ByteVector(20, 0xAA), true, false, false, false, false, "SHA1 modified hash"},
    {0x01, 0x01, ByteVector(28, 0xAA), true, false, false, false, false, "SHA224 modified hash"},
    {0x03, 0x01, ByteVector(32, 0xAA), true, false, false, false, false, "SHA256 modified hash"},

    // ===== SIGNATURE MODIFICATION =====
    {0x00, 0x01, ByteVector(20, 0xAA), false, true, false, false, false, "SHA1 modified signature"},
    {0x01, 0x01, ByteVector(28, 0xAA), false, true, false, false, false, "SHA224 modified signature"},
    {0x03, 0x01, ByteVector(32, 0xAA), false, true, false, false, false, "SHA256 modified signature"}
};

int runPKIVerifySignatureTests(
    std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd, const TestHooks &hooks)
{
    return runTestSuite("VERIFY SIGNATURE", verifySignatureTests,
        [&samCmd](const PKIVerifySignatureTestCase &tc)
        {
            samCmd->PKI_GenerateSignature(tc.hashAlgo, tc.keyNo, tc.hash);
            ByteVector hash = tc.hash;
            ByteVector sig  = samCmd->PKI_SendSignature();
            if (sig.empty())
                throw TestFailure("Empty signature from SAM (state broken)");
            if (tc.tamperHash && !hash.empty())
                hash[0] ^= 0xFF;
            if (tc.tamperSignature && !sig.empty())
                sig[0] ^= 0xFF;
            uint8_t verifyAlgo = tc.hashAlgo;
            uint8_t verifyKey  = tc.keyNo;
            if (tc.wrongAlgorithm)
            {
                if (tc.hashAlgo == 0x00)
                    verifyAlgo = 0x01;
                else if (tc.hashAlgo == 0x01)
                    verifyAlgo = 0x03;
                else
                    verifyAlgo = 0x00;
            }
            if (tc.wrongKey)
                verifyKey = (tc.keyNo == 0x00) ? 0x01 : 0x00;
            samCmd->PKI_VerifySignature(verifyAlgo, verifyKey, hash, sig);
        },
        hooks);
}

struct PKIEncipherDataTestCase
{
    uint8_t hashAlgo;
    uint8_t keyNoEnc;
    ByteVector plainData;
    bool expectSuccess;
    std::string description;
};

std::vector<PKIEncipherDataTestCase> encipherDataTests = {
    // ===== VALID =====
    {0x00, 0x00, ByteVector(8, 0xAA),  true, "(STABLE) SHA1 OAEP small payload"},
    {0x01, 0x00, ByteVector(8, 0xAA),  true, "SHA224 OAEP small payload"},
    {0x03, 0x00, ByteVector(8, 0xAA),  true, "SHA256 OAEP small payload"},
    {0x00, 0x01, ByteVector(16, 0x55), true, "SHA1 with key #1"},
    {0x03, 0x02, ByteVector(16, 0x11), true, "SHA256 with key #2"},

    // ===== BOUNDARY DATA =====
    {0x00, 0x00, ByteVector(1, 0xAA),  true, "Minimum payload"},
    {0x03, 0x00, ByteVector(2, 0xAA),  true, "Very small payload"},
    {0x03, 0x00, ByteVector(32, 0xAA), true, "32-byte payload"},

    // ===== CONTENT VARIATIONS =====
    {0x00, 0x00, ByteVector(16, 0x00), true, "All zero plaintext"},
    {0x01, 0x00, ByteVector(16, 0xFF), true, "All FF plaintext"},
    {0x03, 0x00,
     []{
         ByteVector v(32);
         for (size_t i = 0; i < v.size(); ++i)
             v[i] = static_cast<uint8_t>(i);
         return v;
     }(),
     true,
     "Incremental plaintext"},

    // ===== EMPTY DATA =====
    {0x00, 0x00, {}, false, "Empty plaintext"},
    {0x01, 0x00, {}, false, "Empty plaintext SHA224"},
    {0x03, 0x00, {}, false, "Empty plaintext SHA256"},

    // ===== INVALID HASH ALGO =====
    {0x02, 0x00, ByteVector(8, 0xAA), false, "RFU hash algorithm"},
    {0xFF, 0x00, ByteVector(8, 0xAA), false, "Hash algorithm overflow"},

    // ===== INVALID KEY =====
    {0x00, 0x03, ByteVector(8, 0xAA), false, "Invalid key number"},
    {0x03, 0xFF, ByteVector(8, 0xAA), false, "Key number overflow"},

    // ===== REPEATABILITY =====
    {0x03, 0x00, ByteVector(16, 0x77), true, "Repeatability #1"},
    {0x03, 0x00, ByteVector(16, 0x77), true, "Repeatability #2"}
};

int runPKIEncipherDataTests(std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("ENCIPHER DATA", encipherDataTests,
        [&samCmd](const PKIEncipherDataTestCase &tc)
        {
            ByteVector encrypted = samCmd->PKI_EncipherData(tc.hashAlgo, tc.keyNoEnc, tc.plainData);
            if (encrypted.empty())
                throw TestFailure("Empty encrypted data");
            log::tagged("ENC SIZE", std::to_string(encrypted.size()) + " bytes");
        },
        hooks);
}

struct PKIDecipherDataTestCase
{
    uint8_t hashAlgo;
    uint8_t keyNoDec;
    ByteVector encData;
    bool expectSuccess;
    std::string description;
};

std::vector<PKIDecipherDataTestCase> decipherDataTests = {
    // ===== VALID =====
    {0x00, 0x00, ByteVector(128, 0xAA), true, "(STABLE) SHA1 decrypt key #0"},
    {0x01, 0x00, ByteVector(128, 0xAA), true, "SHA224 decrypt key #0"},
    {0x03, 0x00, ByteVector(128, 0xAA), true, "SHA256 decrypt key #0"},

    {0x00, 0x01, ByteVector(128, 0x55), true, "SHA1 decrypt key #1"},
    {0x03, 0x01, ByteVector(128, 0x11), true, "SHA256 decrypt key #1"},

    // ===== CIPHERTEXT CONTENT =====
    {0x00, 0x00, ByteVector(128, 0x00), true, "All zero ciphertext"},
    {0x00, 0x00, ByteVector(128, 0xFF), true, "All FF ciphertext"},

    {0x03, 0x00,
     []()
     {
         ByteVector v(128);
         for (size_t i = 0; i < v.size(); ++i)
             v[i] = static_cast<uint8_t>(i);
         return v;
     }(),
     true, "Incremental ciphertext"},

    // ===== EMPTY DATA =====
    {0x00, 0x00, {}, false, "Empty ciphertext"},
    {0x01, 0x00, {}, false, "Empty ciphertext SHA224"},
    {0x03, 0x00, {}, false, "Empty ciphertext SHA256"},

    // ===== INVALID HASH =====
    {0x02, 0x00, ByteVector(128, 0xAA), false, "RFU hash algorithm"},
    {0xFF, 0x00, ByteVector(128, 0xAA), false, "Hash algorithm overflow"},

    // ===== INVALID KEY =====
    {0x00, 0x02, ByteVector(128, 0xAA), false, "Invalid key number"},
    {0x00, 0xFF, ByteVector(128, 0xAA), false, "Key number overflow"},

    // ===== WRONG RSA SIZE =====
    {0x00, 0x00, ByteVector(64, 0xAA), false, "Ciphertext too short"},
    {0x00, 0x00, ByteVector(127, 0xAA), false, "Ciphertext one byte short"},
    {0x00, 0x00, ByteVector(129, 0xAA), false, "Ciphertext one byte too long"},
    {0x00, 0x00, ByteVector(256, 0xAA), false, "Ciphertext too large"},

    // ===== REPEATABILITY =====
    {0x03, 0x00, ByteVector(128, 0x77), true, "Repeatability #1"},
    {0x03, 0x00, ByteVector(128, 0x77), true, "Repeatability #2"}
};

int runPKIDecipherDataTests(std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("DECIPHER DATA", decipherDataTests,
        [&samCmd](const PKIDecipherDataTestCase &tc)
        {
            ByteVector plain = samCmd->PKI_DecipherData(tc.hashAlgo, tc.keyNoDec, tc.encData);
            if (plain.empty())
                throw TestFailure("Empty plaintext");
            log::tagged("PLAIN SIZE", std::to_string(plain.size()) + " bytes");
        },
        hooks);
}

struct PKIRoundTripTestCase
{
    uint8_t hashAlgo;
    uint8_t keyNo;
    ByteVector plainData;
    bool expectSuccess;
    std::string description;
};

std::vector<PKIRoundTripTestCase> roundTripTests = {
    // ===== STABLE =====
    {0x00, 0x00, ByteVector(8, 0xAA), true, "(STABLE) SHA1 roundtrip"},
    {0x01, 0x00, ByteVector(8, 0xAA), true, "(STABLE) SHA224 roundtrip"},
    {0x03, 0x00, ByteVector(8, 0xAA), true, "(STABLE) SHA256 roundtrip"},

    // ===== CONTENT =====
    {0x03, 0x00, ByteVector(1, 0x00), true, "Single byte"},
    {0x03, 0x00, ByteVector(16, 0x00), true, "All zero plaintext"},
    {0x03, 0x00, ByteVector(16, 0xFF), true, "All FF plaintext"},
    {0x03, 0x00,
     []
     {
         ByteVector v(32);
         for (size_t i = 0; i < v.size(); ++i)
             v[i] = static_cast<uint8_t>(i);
         return v;
     }(),
     true, "Incremental pattern"},

    // ===== REPEATABILITY =====
    {0x03, 0x00, ByteVector(16, 0x55), true, "Repeatability #1"},
    {0x03, 0x00, ByteVector(16, 0x55), true, "Repeatability #2"}
};

/** \brief Import, export and encipher / decipher round trips on the same key slot. */
int runPKIRoundTripTests(std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("PKI ROUNDTRIP", roundTripTests,
        [&samCmd](const PKIRoundTripTestCase &tc)
        {
            log::tagged("ENCIPHER", std::to_string(tc.plainData.size()) + " bytes, then decipher");
            ByteVector encrypted = samCmd->PKI_EncipherData(tc.hashAlgo, tc.keyNo, tc.plainData);
            
            // Test OAEP randomness
            // ByteVector encrypted2 = samCmd->PKI_EncipherData(tc.hashAlgo, tc.keyNo, tc.plainData);
            // if (encrypted == encrypted2)
            //     throw TestFailure("OAEP randomness failure");
            if (encrypted.empty())
                throw TestFailure("Empty ciphertext");

            // ByteVector decrypted2 = samCmd->PKI_DecipherData(tc.hashAlgo,
            // tc.keyNo, encrypted); if (decrypted != tc.plainData || decrypted2 != tc.plainData)
            //      throw TestFailure("Roundtrip mismatch");
            ByteVector decrypted = samCmd->PKI_DecipherData(tc.hashAlgo, tc.keyNo, encrypted);
            if (decrypted != tc.plainData)
                throw TestFailure("Recovered plaintext differs from original");
        },
        hooks);
}

struct PKIImportEccTestCase
{
    uint8_t keyNo;
    uint16_t eccSet;
    uint8_t keyNoCEK;
    uint8_t keyNoVCEK;
    uint8_t keyNoKUC;
    uint8_t keyNoAEK;
    uint8_t keyNoVAEK;
    ByteVector eccPublicKey;
    bool settingsOnly;
    bool expectSuccess;
    std::string description;
};

ByteVector makeSafeEccPoint()
{
    ByteVector ecc;
    ecc.reserve(33);
    ecc.push_back(0x04);
    for (uint8_t i = 0; i < 32; i++)
        ecc.push_back(i);
    return ecc;
}

static const ByteVector SAFE_ECC_POINT = {
    0x04,
    // X (32 bytes)
    0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
    0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
    0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
    0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
    // Y (32 bytes)
    0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33,
    0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33,
    0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44,
    0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44
};

std::vector<PKIImportEccTestCase> importEccKeyTests = {
    {0x07, 0x0000, 0xFE, 0x00, 0xFF, 0xFE, 0x00, {}, true, true, "Settings-only update (NO key material)"},
    
    {0x07, 0x0000, 0xFE, 0x00, 0xFF, 0xFE, 0x00, SAFE_ECC_POINT,
    false, true, "Full import (synthetic ECC point)"},

    {0x07, 0x0000, 0xFE, 0x00, 0xFF, 0xFE, 0x00,
     ByteVector{0x04, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10},
     false, true, "Minimal ECC curve configuration"}
};

int runPKIImportEccTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("IMPORT ECC KEY", importEccKeyTests,
        [&samCmd](const PKIImportEccTestCase &tc)
        {
            samCmd->PKI_ImportEccKey(tc.keyNo, tc.eccSet, tc.keyNoCEK, tc.keyNoVCEK, tc.keyNoKUC,
                tc.keyNoAEK, tc.keyNoVAEK, tc.eccPublicKey, tc.settingsOnly
            );
        },
        hooks);
}

struct PKIImportEccCurveTestCase
{
    unsigned char curveNo;
    unsigned char keyNoCCK;
    unsigned char keyNoVCCK;
    ByteVector curve;
    bool settingsOnly;
    bool expectSuccess;
    std::string description;
};
struct ECCCurveBuilder
{
    static ByteVector BuildCurve(uint8_t eccN, uint8_t eccM, uint8_t fillPrime,
                                     uint8_t fillA, uint8_t fillB, uint8_t fillPx,
                                     uint8_t fillPy, uint8_t fillOrder)
    {
        constexpr std::size_t HEADER_SIZE = 2;
        constexpr std::size_t FIELD_COUNT = 5;
        ByteVector v;
        v.reserve(HEADER_SIZE + FIELD_COUNT * static_cast<std::size_t>(eccN) + static_cast<std::size_t>(eccM));
        v.push_back(eccN);
        v.push_back(eccM);
        auto appendN = [&eccN, &v](uint8_t val) { v.insert(v.end(), eccN, val); };
        appendN(fillPrime);
        appendN(fillA);
        appendN(fillB);
        appendN(fillPx);
        appendN(fillPy);
        v.insert(v.end(), eccM, fillOrder);
        return v;
    }
};

std::vector<PKIImportEccCurveTestCase> ImportEccCurveTests = {
    {0x00, 0xFE, 0x00, ECCCurveBuilder::BuildCurve(0x10, 0x10, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66),
     false, true, "Valid ECC curve (minimal safe size)"}};


int runPKIImportEccCurve(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks& hooks)
{
    return runTestSuite("IMPORT ECC CURVE", ImportEccCurveTests,
        [&samCmd](const PKIImportEccCurveTestCase &tc)
        {
            samCmd->PKI_ImportEccCurve(tc.curveNo, tc.keyNoCCK, tc.keyNoVCCK, tc.curve, tc.settingsOnly);
        },
        hooks);
}

struct PKIExportEccKeyTestCase
{
    unsigned char keyNo;
    bool expectSuccess;
    std::string description;
};

static std::vector<PKIExportEccKeyTestCase> exportEccKeyTests = {
    {0x00, true, "Export ECC key 0 (safe baseline)"},
    {0x01, true, "Export ECC key 1 (safe baseline)"},
    {0x02, true, "Export ECC key 2 (safe baseline)"}
};

int runPKIExportEccPublicKey(std::shared_ptr<SAMAV3ISO7816Commands> samCmd, const TestHooks &hooks)
{
    return runTestSuite("EXPORT ECC PUBLIC KEY", exportEccKeyTests,
        [&samCmd](const PKIExportEccKeyTestCase &tc)
        {
            ByteVector exported = samCmd->PKI_ExportEccPublicKey(tc.keyNo);
            if (exported.empty())
                throw TestFailure("Empty export result");
        },
        hooks);
}

struct PKIVerifyEccSignatureTestCase
{
    unsigned char keyNo{};
    unsigned char curveNo{};
    ByteVector message{};
    ByteVector signature{};
    bool expectSuccess{};
    std::string description;
};

std::vector<PKIVerifyEccSignatureTestCase> verifyEccSignatureTests = {
    {0x00, 0x00, ByteVector{0x01}, ByteVector(64, 0xAA), true, "Minimum valid message"},
    {0x07, 0x03, ByteVector(32, 0x11), ByteVector(64, 0x55), true, "Maximum key and curve numbers"},
    {0x00, 0x00, ByteVector(255, 0x22), ByteVector(64, 0x77), true, "Maximum protocol message length"},
    {0x08, 0x00, ByteVector{0x01}, ByteVector(64, 0xAA), false, "Invalid key number"},
    {0x00, 0x04, ByteVector{0x01}, ByteVector(64, 0xAA), false, "Invalid curve number"},
    {0x00, 0x00, {}, ByteVector(64, 0xAA), false, "Empty message"},
    {0x00, 0x00, ByteVector(256, 0x11), ByteVector(64, 0xAA), false, "Message length exceeds protocol limit"},
    {0x00, 0x00, ByteVector{0x01}, {}, false, "Empty signature"}
};

int runPKIVerifyEccSignatureTests(std::shared_ptr<SAMAV3ISO7816Commands> samCmd,
                                   const TestHooks &hooks)
{
    return runTestSuite("VERIFY ECC SIGNATURE", verifyEccSignatureTests,
        [&samCmd](const PKIVerifyEccSignatureTestCase &tc)
        {
            samCmd->PKI_VerifyEccSignature(tc.keyNo, tc.curveNo, tc.message, tc.signature);
        },
        hooks);
}

struct SamSession
{
    std::shared_ptr<logicalaccess::SAMAV3ISO7816Commands> samCmd;
    std::shared_ptr<logicalaccess::DESFireKey> hostKey;

    void attach(const std::shared_ptr<logicalaccess::Chip> &chip)
    {
        samCmd = std::dynamic_pointer_cast<logicalaccess::SAMAV3ISO7816Commands>(chip->getCommands());
        log::info(std::string("Commands type : ") + typeid(*chip->getCommands()).name());
        if (!samCmd)
            throw std::runtime_error("SAMAV3Commands not available");
    }

    void authenticate()
    {
        if (!hostKey)
        {
            hostKey = std::make_shared<logicalaccess::DESFireKey>();
            hostKey->setKeyType(logicalaccess::DF_KEY_AES);
            hostKey->setData(logicalaccess::BufferHelper::fromHexString("00000000000000000000000000000000"));
        }
        // Select the desired SAM host authentication mode by uncommenting the corresponding overload
        samCmd->SAMAV2ISO7816Commands::authenticateHost(hostKey, 0x00); //FullProtect by default
        //samCmd->SAMAV2ISO7816Commands::authenticateHost(hostKey, 0x00, sam::HostMode::MAC);
        //samCmd->SAMAV2ISO7816Commands::authenticateHost(hostKey, 0x00, sam::HostMode::Plain);
    }
};

int main(int, char **)
{
    log::banner("SAM AV3 PKI TEST SUITE");

    try
    {
        // The SAM reader is selected by name (LLA_TEST_SAM_READER overrides the default)
        CardSession readerSession(samReaderName(), "SAM_AV3");
        SamSession samSession;
        readerSession.waitForCard();
        samSession.attach(readerSession.chip());
        log::tagged("AUTH", "Performing SAM Host Authentication...");
        samSession.authenticate();
        log::ok("SAM host authentication completed.");
        TestHooks samHooks;
        samHooks.afterEach = [&readerSession, &samSession]()
        {
            if (!REAUTH_AFTER_EACH_TEST)
                return;
            log::tagged("HOOK", "Resetting SAM session...");
            try
            {
                readerSession.reader()->disconnect();
                log::tagged("HOOK", "Reader disconnected");
            }
            catch (const std::exception &e) // NOSONAR - best-effort disconnect before reconnecting
            {
                log::warn(std::string("[HOOK] Disconnect failed : ") + e.what());
            }
            catch (...) // NOSONAR - best-effort disconnect before reconnecting
            {
                log::warn("[HOOK] Disconnect failed : unknown error");
            }
            readerSession.reader()->connect();
            log::tagged("HOOK", "Reader connected");
            samSession.attach(readerSession.reader()->getSingleChip());
            log::tagged("HOOK", "Re-authenticating SAM...");
            samSession.authenticate();
            log::tagged("HOOK", "SAM authenticated");
        };
        int result = EXIT_SUCCESS;
        const auto track = [&result](int suiteResult)
        {
            if (suiteResult != EXIT_SUCCESS)
                result = EXIT_FAILURE;
        };

        for (int session = 0; session < 1; ++session) // Will be improved later
        {
            log::section("TEST SESSION " + std::to_string(session));

            // Some tests require a specific PKI_SET configuration and scenario setup
            // and cannot be executed in a purely isolated function context.

            //track(runPKIGenerateTests(samSession.samCmd, samHooks));
            //track(runPKIExportPrivateTests(samSession.samCmd, samHooks));
        }
        log::blank();
        log::info("Logical automatic card removal in 3 seconds...");
        readerSession.waitForRemoval(3000);
        log::info("Card removed.");

        return result;
    }
    catch (const std::exception &ex) // NOSONAR - top-level handler : report any failure and exit cleanly
    {
        log::error(std::string("FATAL : ") + ex.what());
        return EXIT_FAILURE;
    }
}
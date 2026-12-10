#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaputils.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <cstdint>

namespace logicalaccess
{

// ----------------------------------------
// Key validation utilities
// ----------------------------------------

bool NedapUtils::isKeyEmpty(const NedapAes128Key &key) noexcept
{
    return std::all_of(key.begin(), key.end(), [](std::uint8_t byte) { return byte == 0x00; });
}

void NedapUtils::validateAESKeySize(const ByteVector &key, const char *description)
{
    EXCEPTION_ASSERT_WITH_LOG(key.size() == NedapConstants::Crypto::AES_128_KEY_SIZE,
        LibLogicalAccessException, description);
}

void NedapUtils::validateKeyNotEmpty(const NedapAes128Key &key, const char *description)
{
    EXCEPTION_ASSERT_WITH_LOG(!isKeyEmpty(key), LibLogicalAccessException, description);
}

void NedapUtils::validateCommunicationMode(EncryptionMode mode, const char *description)
{
    EXCEPTION_ASSERT_WITH_LOG(mode == CM_PLAIN || mode == CM_MAC || mode == CM_ENCRYPT,
        LibLogicalAccessException, description);
}

// ----------------------------------------
// Response validation utilities
// ----------------------------------------

void NedapUtils::validateResponseStatus(const ISO7816Response &response, std::uint16_t expectedStatusWord,
                                        const char *message)
{
    const std::uint16_t actualStatusWord =
        (static_cast<std::uint16_t>(response.getSW1()) << 8) | static_cast<std::uint16_t>(response.getSW2());

    EXCEPTION_ASSERT_WITH_LOG(actualStatusWord == expectedStatusWord, LibLogicalAccessException, message);
}

void NedapUtils::validateCredentialEncoding(const ByteVector &credential, NedapCredentialFormat format)
{
    EXCEPTION_ASSERT_WITH_LOG(credential.size() == NedapConstants::Credential::CARD_NUMBER_SIZE,
        LibLogicalAccessException, "NEDAP credential file length is invalid.");

    switch (format)
    {
    case NedapCredentialFormat::BCD:
        EXCEPTION_ASSERT_WITH_LOG(std::all_of(credential.begin(), credential.end(), [](std::uint8_t byte)
                                  { return (byte & 0x0FU) <= 0x09U && (byte >> 4) <= 0x09U; }),
            LibLogicalAccessException, "NEDAP credential file contains invalid BCD data.");
        break;

    case NedapCredentialFormat::HEX:
        // Raw binary credential: every byte value is valid.
        break;

    case NedapCredentialFormat::ASCII:
        EXCEPTION_ASSERT_WITH_LOG(std::all_of(credential.begin(), credential.end(), [](std::uint8_t byte)
                                              { return byte >= 0x20U && byte <= 0x7EU; }),
            LibLogicalAccessException, "NEDAP credential file contains invalid ASCII data.");
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unsupported NEDAP credential format.");
    }
}

// ----------------------------------------
// Byte manipulation utilities
// ----------------------------------------

ByteVector NedapUtils::toByteVector(const NedapAes128Key &key)
{
    return ByteVector(key.begin(), key.end());
}

ByteVector NedapUtils::toByteVector(const NedapConstants::AID::NedapAID &aid)
{
    return ByteVector(aid.begin(), aid.end());
}

ByteVector NedapUtils::rotateLeft(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty(), LibLogicalAccessException, "Cannot rotate an empty AES block.");

    ByteVector result(data.begin() + 1, data.end());
    result.push_back(data.front());

    return result;
}

} // namespace logicalaccess
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefcienvelope.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

namespace logicalaccess
{

NedapGoogleFCIEnvelope::NedapGoogleFCIEnvelope()
    : initializationVector_{}
    , mac_{}
{
}

const NedapGoogleFCIEnvelope::InitializationVector &NedapGoogleFCIEnvelope::getInitializationVector() const noexcept
{
    return initializationVector_;
}

const ByteVector &NedapGoogleFCIEnvelope::getCiphertext() const noexcept
{
    return ciphertext_;
}

const NedapGoogleFCIEnvelope::Mac &NedapGoogleFCIEnvelope::getMac() const noexcept
{
    return mac_;
}

bool NedapGoogleFCIEnvelope::decodeDerLength(const std::uint8_t *data, std::size_t available,
                                             std::size_t &decodedLength, std::size_t &encodedLength)
{
    decodedLength = 0;
    encodedLength = 0;

    if (!data || available == 0)
        return false;

    const std::uint8_t first = data[0];

    // DER short-form length
    if ((first & 0x80) == 0)
    {
        decodedLength = first;
        encodedLength = 1;
        return true;
    }

    const std::size_t lengthBytes = first & 0x7F;

    // Indefinite length is prohibited by DER
    if (lengthBytes == 0 || lengthBytes > sizeof(std::size_t) || lengthBytes > available - 1)
        return false;

    // DER prohibits leading zeroes
    if (data[1] == 0)
        return false;

    std::size_t value = 0;

    for (std::size_t i = 0; i < lengthBytes; ++i)
    {
        if (value > (std::numeric_limits<std::size_t>::max() >> 8))
            return false;

        value = (value << 8) | static_cast<std::size_t>(data[1 + i]);
    }

    // Long form mustn't encode a short form value
    if (value < 128)
        return false;

    // Require the minimum number of length octets.
    std::size_t minimumBytes = 0;
    std::size_t temporary    = value;

    while (temporary != 0)
    {
        ++minimumBytes;
        temporary >>= 8;
    }

    if (minimumBytes != lengthBytes)
        return false;

    decodedLength = value;
    encodedLength = 1 + lengthBytes;

    return true;
}

NedapGoogleFCIEnvelopeStatus NedapGoogleFCIEnvelope::parse(const ByteVector &data, NedapGoogleFCIEnvelope &envelope)
{
    if (data.size() < 2)
        return NedapGoogleFCIEnvelopeStatus::InvalidLength;

    if (data[0] != NedapConstants::FCI::ENCRYPTED_TAG)
        return NedapGoogleFCIEnvelopeStatus::InvalidTag;

    std::size_t payloadLength = 0;
    std::size_t derLengthSize = 0;

    if (!decodeDerLength(data.data() + 1, data.size() - 1, payloadLength, derLengthSize))
        return NedapGoogleFCIEnvelopeStatus::InvalidDerEncoding;

    const std::size_t headerLength = 1 + derLengthSize;

    if (payloadLength != data.size() - headerLength)
        return NedapGoogleFCIEnvelopeStatus::InvalidLength;

    const std::size_t minimumPayloadLength = NedapConstants::FCI::ENCRYPTED_IV_SIZE +
                                             NedapConstants::Crypto::AES_BLOCK_SIZE +
                                             NedapConstants::Crypto::AES_CMAC_TRUNCATED_SIZE;

    if (payloadLength < minimumPayloadLength)
        return NedapGoogleFCIEnvelopeStatus::InvalidLength;

    const std::size_t ciphertextLength =
        payloadLength - NedapConstants::FCI::ENCRYPTED_IV_SIZE - NedapConstants::Crypto::AES_CMAC_TRUNCATED_SIZE;

    if (ciphertextLength % NedapConstants::Crypto::AES_BLOCK_SIZE != 0)
        return NedapGoogleFCIEnvelopeStatus::InvalidCiphertextLength;

    const auto payload    = data.begin() + static_cast<std::ptrdiff_t>(headerLength);
    const auto ciphertext = payload + static_cast<std::ptrdiff_t>(NedapConstants::FCI::ENCRYPTED_IV_SIZE);
    const auto mac        = ciphertext + static_cast<std::ptrdiff_t>(ciphertextLength);

    NedapGoogleFCIEnvelope parsed;

    std::copy(payload, ciphertext, parsed.initializationVector_.begin());
    parsed.ciphertext_.assign(ciphertext, mac);
    std::copy(mac, data.end(), parsed.mac_.begin());

    envelope = std::move(parsed);
    return NedapGoogleFCIEnvelopeStatus::Success;
}

} // namespace logicalaccess
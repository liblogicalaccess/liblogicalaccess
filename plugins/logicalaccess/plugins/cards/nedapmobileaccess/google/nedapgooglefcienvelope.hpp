#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

/**
 * \brief Google Wallet encrypted FCI envelope parsing status.
 */
enum class NedapGoogleFCIEnvelopeStatus : std::uint8_t
{
    Success = 0,
    InvalidTag,
    InvalidLength,
    InvalidDerEncoding,
    InvalidCiphertextLength
};

/**
 * \brief Parsed encrypted Google FCI envelope.
 *
 * Contains the cryptographic components extracted from the C0 envelope.
 *
 * Expected structure : C0 | DER Length | IV | Ciphertext | MAC
 *
 * The envelope contains :
 * - A 16 byte initialization vector
 * - AES-CBC ciphertext
 * - An 8 byte truncated authentication code
 *
 * This class only parses and validates the envelope structure. It does not perform cryptographic operations.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleFCIEnvelope
{
  public:

    // Types
    using InitializationVector = std::array<std::uint8_t, NedapConstants::FCI::ENCRYPTED_IV_SIZE>;
    using Mac                  = std::array<std::uint8_t, NedapConstants::Crypto::AES_CMAC_TRUNCATED_SIZE>;

    NedapGoogleFCIEnvelope();

    /**
     * \brief Parse a complete C0 DER envelope.
     *
     * Expected structure : C0 | DER Length | IV | Ciphertext | MAC
     *
     * The destination envelope remains unchanged if parsing fails.
     *
     * A successful parse guarantees a non-empty, AES block-aligned ciphertext.
     *
     * \param data Encoded envelope.
     * \param envelope Output parsed envelope.
     *
     * \return Parsing status.
     */
    static NedapGoogleFCIEnvelopeStatus parse(const ByteVector &data, NedapGoogleFCIEnvelope &envelope);

    const InitializationVector &getInitializationVector() const noexcept;
    const ByteVector &getCiphertext() const noexcept;
    const Mac &getMac() const noexcept;

  private:
    /**
     * \brief Decode a DER length field.
     *
     * Supports short-form and long-form DER lengths.
     *
     * Indefinite lengths and non minimal encodings are rejected.
     *
     * \param data DER length field.
     * \param available Number of available bytes.
     * \param decodedLength Decoded length.
     * \param encodedLength Number of bytes consumed by the length field.
     *
     * \return true if decoding succeeds.
     */
    static bool decodeDerLength(const std::uint8_t *data, std::size_t available,
                                std::size_t &decodedLength, std::size_t &encodedLength);

    InitializationVector initializationVector_{};
    ByteVector ciphertext_;
    Mac mac_{};
};

} // namespace logicalaccess
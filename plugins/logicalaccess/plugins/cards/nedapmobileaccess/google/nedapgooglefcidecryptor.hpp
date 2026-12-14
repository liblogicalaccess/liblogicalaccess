#pragma once

#include <cstdint>
#include <string>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>

namespace logicalaccess
{

enum class NedapFCIDecryptionStatus : std::uint8_t
{
    Success = 0,
    InvalidArgument,
    InvalidEnvelope,
    InvalidLength,
    IntegrityCheckFailed,
    DecryptionFailed,
    InvalidPadding,
    CryptographicOperationFailed
};

struct LLA_CARDS_NEDAPMOBILEACCESS_API NedapFCIDecryptionResult
{
    NedapFCIDecryptionStatus status = NedapFCIDecryptionStatus::InvalidArgument;
    ByteVector plaintext;
    std::string message;

    NedapFCIDecryptionResult();

    bool success() const noexcept;
};

/**
 * \brief Authenticates and decrypts an encrypted Google Wallet FCI.
 *
 * Implements the NEDAP MIFARE 2GO FCI protection scheme.
 *
 * Processing order :
 *   - Parse and validate the C0 DER envelope.
 *   - Calculate AES 128 CMAC.
 *   - Verify the truncated MAC in constant time.
 *   - Decrypt using AES 128 CBC without automatic padding.
 *   - Validate and remove ISO/IEC 7816-4 padding.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapGoogleFCIDecryptor
{
  public:
    /**
     * \brief Verify and decrypt an encrypted Google FCI envelope.
     *
     * \param encryptedFci Complete C0 TLV envelope.
     * \param protectionKey AES 128 FCI protection key.
     *
     * \return Decryption result containing the plaintext FCI.
     */
    static NedapFCIDecryptionResult decrypt(const ByteVector &encryptedFci, const NedapAes128Key &protectionKey);

  private:
    NedapGoogleFCIDecryptor() = delete;
};

} // namespace logicalaccess
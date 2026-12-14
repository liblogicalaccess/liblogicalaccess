#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefcidecryptor.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefcienvelope.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>

#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>

#include <openssl/crypto.h>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <utility>
#include <string>

namespace logicalaccess
{

namespace
{

/**
 * \brief Create a failed decryption result
 */
NedapFCIDecryptionResult makeFailure(NedapFCIDecryptionStatus status, const std::string &message)
{
    NedapFCIDecryptionResult result;
    result.status  = status;
    result.message = message;
    return result;
}

/**
 * Constant-time comparison of the truncated authentication code.
 */
bool verifyMac(const ByteVector &calculatedMac, const NedapGoogleFCIEnvelope::Mac &receivedMac)
{
    if (calculatedMac.size() != NedapConstants::Crypto::AES_CMAC_SIZE)
        return false;

    return CRYPTO_memcmp(calculatedMac.data(), receivedMac.data(), NedapConstants::Crypto::AES_CMAC_TRUNCATED_SIZE) == 0;
}

/**
 * \brief Remove ISO/IEC 7816-4 padding
 *
 * Expected padding : 80 00 00 00 ...
 *
 * The padding marker must occur within the final AES block.
 */
bool removeIso7816Padding(ByteVector &plaintext)
{
    if (plaintext.empty() || plaintext.size() % NedapConstants::Crypto::AES_BLOCK_SIZE != 0)
        return false;

    const std::size_t minimumPosition = plaintext.size() > NedapConstants::Crypto::AES_BLOCK_SIZE
            ? plaintext.size() - NedapConstants::Crypto::AES_BLOCK_SIZE
            : 0;

    std::size_t position = plaintext.size();

    while (position > minimumPosition)
    {
        --position;

        if (plaintext[position] == 0x00)
            continue;

        if (plaintext[position] != 0x80)
            return false;

        // An empty FCI is not accepted
        if (position == 0)
            return false;

        std::fill(plaintext.begin() + position, plaintext.end(), 0x00);

        plaintext.resize(position);

        return true;
    }

    return false;
}

} // namespace

// ----------------------------------------
// Result
// ----------------------------------------

NedapFCIDecryptionResult::NedapFCIDecryptionResult() = default;

bool NedapFCIDecryptionResult::success() const noexcept
{
    return status == NedapFCIDecryptionStatus::Success;
}

// ----------------------------------------
// Google FCI decryptor
// ----------------------------------------

NedapFCIDecryptionResult
NedapGoogleFCIDecryptor::decrypt(const ByteVector &encryptedFci, const NedapAes128Key &protectionKey)
{
    if (encryptedFci.empty())
        return makeFailure(NedapFCIDecryptionStatus::InvalidArgument, "Encrypted Google FCI is empty.");

    // Parse the C0 envelope. A successful parse guarantees a non-empty, block-aligned ciphertext.
    NedapGoogleFCIEnvelope envelope;

    if (NedapGoogleFCIEnvelope::parse(encryptedFci, envelope) !=
        NedapGoogleFCIEnvelopeStatus::Success)
        return makeFailure(NedapFCIDecryptionStatus::InvalidEnvelope, "Invalid Google FCI encrypted envelope.");

    const auto &iv         = envelope.getInitializationVector();
    const auto &ciphertext = envelope.getCiphertext();

    ByteVector key(protectionKey.begin(), protectionKey.end());
    const security::SecureZeroGuard keyGuard({&key});

    // Authenticate BEFORE decrypting : CMAC over IV || ciphertext
    ByteVector authenticationData(iv.begin(), iv.end());
    authenticationData.insert(authenticationData.end(), ciphertext.begin(), ciphertext.end());

    ByteVector calculatedMac;

    try
    {
        calculatedMac = openssl::CMACCrypto::cmac(key, "aes", authenticationData);
    }
    catch (const std::exception &) // NOSONAR - status-returning API : any crypto backend failure maps to a status
    {
        return makeFailure(NedapFCIDecryptionStatus::CryptographicOperationFailed,
            "AES-CMAC calculation failed.");
    }

    if (calculatedMac.size() != NedapConstants::Crypto::AES_CMAC_SIZE)
        return makeFailure(NedapFCIDecryptionStatus::CryptographicOperationFailed,
            "Unexpected AES-CMAC output length.");

    if (!verifyMac(calculatedMac, envelope.getMac()))
        return makeFailure(NedapFCIDecryptionStatus::IntegrityCheckFailed,
            "Google FCI authentication failed : MAC mismatch.");

    // AES-128-CBC decryption without automatic padding.
    ByteVector plaintext;

    try
    {
        plaintext = AESHelper::AESDecrypt(ciphertext, key, ByteVector(iv.begin(), iv.end()));
    }
    catch (const std::exception &) // NOSONAR - status-returning API : any crypto backend failure maps to a status
    {
        return makeFailure(NedapFCIDecryptionStatus::DecryptionFailed, "AES-CBC decryption failed.");
    }

    if (plaintext.size() != ciphertext.size())
        return makeFailure(NedapFCIDecryptionStatus::DecryptionFailed, "Unexpected AES-CBC plaintext length.");

    if (!removeIso7816Padding(plaintext))
        return makeFailure(NedapFCIDecryptionStatus::InvalidPadding, "Invalid ISO/IEC 7816-4 padding.");

    NedapFCIDecryptionResult result;
    result.status    = NedapFCIDecryptionStatus::Success;
    result.plaintext = std::move(plaintext);

    return result;
}

} // namespace logicalaccess
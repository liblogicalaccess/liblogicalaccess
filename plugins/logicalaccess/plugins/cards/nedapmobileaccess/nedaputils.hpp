#pragma once

#include <cstdint>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/lla_cards_nedapmobileaccess_api.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816response.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelocation.hpp>

namespace logicalaccess
{

/**
 * \brief Shared utility functions for NEDAP Mobile Access module.
 *
 * Provides the validation and byte helpers used across the NEDAP module.
 */
class LLA_CARDS_NEDAPMOBILEACCESS_API NedapUtils
{
  public:
	NedapUtils() = delete;

	// ----------------------------------------
	// Key validation utilities
	// ----------------------------------------

	/**
	 * \brief Check if an AES-128 key is all zeros (unconfigured).
	 *
	 * \param key The key to check.
	 *
	 * \return true if all bytes are 0x00, false otherwise.
	 */
	static bool isKeyEmpty(const NedapAes128Key &key) noexcept;

	/**
	 * \brief Validate AES-128 key size.
	 *
	 * \param key The key to validate.
	 * \param description Error message if validation fails.
	 *
	 * \throws LibLogicalAccessException if key size is not 16 bytes.
	 */
	static void validateAESKeySize(const ByteVector &key, const char *description);

	/**
	 * \brief Validate that a key array is not empty (all zeros).
	 *
	 * \param key The key to validate.
	 * \param description Error message if validation fails.
	 *
	 * \throws LibLogicalAccessException if key is all zeros.
	 */
	static void validateKeyNotEmpty(const NedapAes128Key &key, const char *description);

	/**
	 * \brief Validate that a DESFire communication mode is one of PLAIN, MAC or ENCRYPT.
	 *
	 * \param mode The communication mode to validate.
	 * \param description Error message if validation fails.
	 *
	 * \throws LibLogicalAccessException if the mode is unknown or unsupported.
	 */
	static void validateCommunicationMode(EncryptionMode mode, const char *description);

	// ----------------------------------------
	// Response validation utilities
	// ----------------------------------------

	/**
	 * \brief Validate ISO7816 response status word.
	 *
	 * \param response The response to validate.
	 * \param expectedStatusWord The expected status word.
	 * \param message Error message if validation fails.
	 *
	 * \throws LibLogicalAccessException if status word doesn't match.
	 */
	static void validateResponseStatus(const ISO7816Response &response, std::uint16_t expectedStatusWord,
										const char *message);

	/**
	 * \brief Validate credential data encoding.
	 *
	 * \param credential The credential bytes to validate.
	 * \param format The expected format (BCD, HEX, ASCII).
	 *
	 * \throws LibLogicalAccessException if credential encoding is invalid.
	 */
	static void validateCredentialEncoding(const ByteVector &credential, NedapCredentialFormat format);

	// ----------------------------------------
	// Byte manipulation utilities
	// ----------------------------------------

	/**
	 * \brief Convert an AES-128 key array to ByteVector.
	 *
	 * \param key The key array to convert.
	 *
	 * \return ByteVector containing the key bytes.
	 */
	static ByteVector toByteVector(const NedapAes128Key &key);

	/**
	 * \brief Convert a DESFire AID array to ByteVector, in NEDAP notation (F056C1).
	 */
	static ByteVector toByteVector(const NedapConstants::AID::NedapAID &aid);


	/**
	 * \brief Rotate bytes left (circular shift).
	 *
	 * \param data The data to rotate.
	 *
	 * \return Data with the first byte moved to the end.
	 *
	 * \throws LibLogicalAccessException if data is empty.
	 */
	static ByteVector rotateLeft(const ByteVector &data);

};

} // namespace logicalaccess
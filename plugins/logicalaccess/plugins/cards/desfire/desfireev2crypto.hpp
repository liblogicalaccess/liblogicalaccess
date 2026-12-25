#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <tuple>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecrypto.hpp>

namespace logicalaccess
{
/**
 * Collection of function to help with DESFire crypto operation.
 */
class LLA_CARDS_DESFIRE_API DESFireEV2Crypto : public DESFireCrypto
{
  public:
    DESFireEV2Crypto()
        : d_macSessionKey()
        , ti_()
        , cmdctr_()
    {
    }

    /**
     * @param rndb: challenge from the reader
     * @param rnda: random from us.
     */
    static ByteVector get_challenge_response(ByteVector rndb, const ByteVector &rnda);

    /**
     * Finalize the AuthEV2 process.
     *
     * @param data is the encrypted data sent by the chip.
     * @return the Transaction Identifier.
     */
    static ByteVector auth_ev2_part2(const ByteVector &data, const ByteVector &rnda);

    /**
     * Derive 16- or 32-byte session keys using the authentication key length.
     * The CMAC callback returns a 16-byte AES-CMAC block for each KDF input.
     */
    void generateSessionKey(const ByteVector &key_data, const ByteVector &rnda, const ByteVector &rndb);

    /**
     * \brief Derive the session keys from the authentication key. See the first overload.
     */
    void generateSessionKey(std::shared_ptr<Key> key, const ByteVector &rnda,
                            const ByteVector &rndb);

    /**
     * \brief Derive the session keys when the authentication key can't be read.
     * \param rnda The random number of the reader.
     * \param rndb The random number of the card.
     * \param cmac Computes an AES-CMAC with the authentication key.
     * \param sessionKeySize 16 or 32 bytes.
     */
    void generateSessionKey(const ByteVector &rnda, const ByteVector &rndb,
                            const std::function<ByteVector(const ByteVector &)> &cmac,
                            std::size_t sessionKeySize = 16);

    /**
     * \brief Set the transaction identifier, 4 bytes given by the card during the authentication.
     */
    void setTI(const ByteVector &ti)
    {
        ti_ = ti;
    }

    const ByteVector &getTI() const
    {
        return ti_;
    }

    /**
     * \brief Set the number of commands sent since the authentication. It is part of the MAC.
     */
    void setCmdCtr(std::uint16_t i)
    {
        cmdctr_ = i;
    }

    std::uint16_t getCmdCtr() const
    {
        return cmdctr_;
    }

    /**
     * \brief Verify MAC into the buffer.
     * \param end True if it's the last buffer, false otherwise
     * \param data The data buffer
     * \return True on success, false otherwise.
     */
    bool verifyMAC(bool end, const ByteVector &data) override;

    /**
     * \brief Generate MAC for the total buffer.
     * \param data The data buffer part
     * \return The MACed data buffer
     */
    ByteVector generateMAC(unsigned char cmd, const ByteVector &data) override;

    /**
     * \brief Encrypt a buffer for the DESFire card.
     * \param data The data buffer
     * \param param The parameters.
     * \return The encrypted data buffer
     */
    ByteVector desfireEncrypt(const ByteVector &data,
                              const ByteVector &param = ByteVector(),
                              bool calccrc            = true) override;

    /**
     * \brief Get the deciphered data into a buffer.
     * \param length The excepted deciphered data buffer length, or 0 to automatic.
     * \return data The deciphered data buffer
     */
    ByteVector desfireDecrypt(std::size_t length) override;

    ByteVector changeKey_PICC(unsigned char keyno, ByteVector oldKeyDiversify,
                              std::shared_ptr<DESFireKey> newkey,
                              ByteVector newKeyDiversify,
                              unsigned char keysetno = 0) override;

    /**
     * \brief Copy the known keys of the active key set to another one, for the selected application.
     */
    void duplicateCurrentKeySet(std::uint8_t keySetNb);

    /**
     * \brief Copy the known keys of a key set to another one, for the selected application.
     * The first argument is the key set to copy, and the second one is the key set that receives the
     * keys.
     */
    void duplicateKeySet(std::uint8_t keySetNb, std::uint8_t keySetNbToDuplicate);

    void setKeySetCryptoType(std::uint8_t keySetNb, DESFireKeyType cryptoMethod);

    /**
     * \brief The current mac session key.
     */
    ByteVector d_macSessionKey;

    /**
     * \brief Keep one byte out of two of an AES-CMAC, as DESFire EV2 does: 8 bytes for 16.
     */
    static ByteVector truncateMAC(const ByteVector &full_mac);

    /**
     * \brief Invalidates the current authentication session
     *
     * Clears all authentication and secure-messaging state, including session keys, authentication nonces,
     * transaction state, and secure-messaging chaining state
     *
     * The application selection and configured key store are preserved
     *
     * This must be called whenever the current authentication session is no longer valid and must not be reused
     */
    void invalidateAuthentication() override;
    
    /**
     * \brief Initialize the DUOX secure-messaging state.
     *
     * Resets the command counter and initializes the AES cipher and MAC size required by DUOX secure messaging.
     */
    void initializeSecureMessagingState();

  private:
    ByteVector getIVEncrypt(bool cmdData);

    static std::tuple<ByteVector, ByteVector> getSV(const ByteVector &rnda, const ByteVector &rndb,
                                                   std::uint16_t counter, std::uint16_t length);

    ByteVector ti_;
    std::uint16_t cmdctr_;
};
} // namespace logicalaccess

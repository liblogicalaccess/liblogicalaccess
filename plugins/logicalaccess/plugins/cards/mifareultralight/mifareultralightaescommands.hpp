/**
 * \file mifareultralightaescommands.hpp
 * \brief Mifare Ultralight AES commands.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTAESCOMMANDS_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTAESCOMMANDS_HPP

#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightrawcommands.hpp>

#include <memory>

namespace logicalaccess
{
/**
 * \brief The keys of a Mifare Ultralight AES.
 */
enum class MifareUltralightAESKeyNumber : unsigned char
{
    DataProtection = 0x00, /**< \brief Opens the protected pages. */
    UIDRetrieval   = 0x01, /**< \brief Only shows the real identifier. */
    Originality    = 0x02  /**< \brief Known by NXP only. */
};

/**
 * \brief The settings of a Mifare Ultralight AES (pages 29h and 2Ah).
 *
 * The card only uses a change of randomID, protectedFrom and protectReading once it has left
 * the field of the reader.
 */
struct LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightAESConfiguration
{
    /// Value of protectedFrom when no page is protected.
    static constexpr unsigned char NO_PROTECTION = 0x3C;

    bool randomID        = false; /**< \brief Hide the identifier until an authentication. */
    bool secureMessaging = false; /**< \brief Require a MAC after an authentication. */
    unsigned char protectedFrom = NO_PROTECTION; /**< \brief First page that needs the key. */
    bool protectReading     = true; /**< \brief If false, only writing needs the key. */
    bool lockConfiguration  = false; /**< \brief Freeze these settings. It can't be undone. */
    bool freeCounterIncrement = true; /**< \brief Counter 2 changes without authentication. */
    bool freeCounterRead      = true; /**< \brief Counter 2 is read without authentication. */
    unsigned char virtualCardType = 0x05;
    uint16_t failedAuthenticationLimit = 0; /**< \brief 0 for no limit, 1022 at most. */

    /**
     * \brief Get the settings from the bytes of the two pages.
     */
    static MifareUltralightAESConfiguration decode(const ByteVector &pages);

    /**
     * \brief Get the bytes of the two pages.
     */
    ByteVector encode() const;
};

/**
 * \brief The commands that Mifare Ultralight AES adds to Mifare Ultralight.
 *
 * With secure messaging, every command after the authentication has a MAC, and so does its
 * answer. If one of them is refused, the session is over: authenticate again.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightAESCommands
    : public MifareUltralightRawCommands
{
  public:
    /**
     * \brief Authenticate with one of the keys.
     *
     * The card may be configured to refuse any key for good after some failures.
     * \param key The key, in the memory of the computer. If it is null or empty, the one of a
     * new card is used: zeros.
     * \param number Which key of the card it is.
     * \param secureMessaging Is secure messaging enabled on this card? The card doesn't tell
     * it: with the wrong value, it refuses the next commands.
     */
    void authenticate(std::shared_ptr<AES128Key> key,
                      MifareUltralightAESKeyNumber number =
                          MifareUltralightAESKeyNumber::DataProtection,
                      bool secureMessaging = false);

    /**
     * \brief Are the commands sent with a MAC?
     */
    bool hasSecureSession() const { return !d_sessionKey.empty(); }

    /**
     * \brief Forget the current session, for example when the card has left the reader.
     */
    void resetSession();

    /**
     * \brief Write a key in the card. If AUTH0 protects the pages of the keys,
     * authenticate first.
     * \param key The new key. If it is null or empty, the key of the card isn't changed.
     * \param number Which key to change, not the originality one.
     */
    void changeKey(std::shared_ptr<AES128Key> key,
                   MifareUltralightAESKeyNumber number =
                       MifareUltralightAESKeyNumber::DataProtection);

    /**
     * \brief Forbid the change of a key, or of the locks themselves. This can't be undone.
     * \param dataProtection Lock the data protection key.
     * \param uidRetrieval Lock the identifier retrieval key.
     * \param locks Lock the locks.
     */
    void lockKeys(bool dataProtection, bool uidRetrieval, bool locks);

    MifareUltralightAESConfiguration readConfiguration();

    /**
     * \brief Write the settings. Write the keys before.
     */
    void writeConfiguration(const MifareUltralightAESConfiguration &configuration);

    /**
     * \brief Read the 7-byte identifier. With a random one, authenticate first: before that,
     * it is only zeros.
     */
    ByteVector readUID();

    /**
     * \brief Read the originality signature (READ_SIG), 48 bytes.
     */
    ByteVector readSignature();

    /**
     * \brief Check that the signature is the one of NXP for the identifier of the card.
     */
    bool checkOriginality();

    /**
     * \brief Check a signature with the public key of NXP.
     */
    static bool verifySignature(const ByteVector &uid, const ByteVector &signature);

    /**
     * \brief Replace the signature of NXP by another one (WRITE_SIG). It must be unlocked.
     * \param signature The new signature, 48 bytes.
     */
    void writeSignature(const ByteVector &signature);

    enum class SignatureLock : unsigned char
    {
        Unlocked          = 0x00,
        Locked            = 0x01,
        PermanentlyLocked = 0x02
    };

    /**
     * \brief Allow or forbid the change of the signature (LOCK_SIG).
     */
    void lockSignature(SignatureLock lock);

  protected:
    ByteVector exchange(const ByteVector &data) override;

    /// Read 4 pages.
    ByteVector readProtectedPages(int page);

    /// Write a page of 4 bytes.
    void writeProtectedPage(int page, const ByteVector &data);

    /// Called around the commands that the reader must not interrupt.
    virtual void startExchanges() {}
    virtual void stopExchanges() {}

    /// The random number of the authentication.
    virtual ByteVector generateRandom();

  private:
    ByteVector computeMAC(const ByteVector &data) const;

    void authenticate(const ByteVector &key, MifareUltralightAESKeyNumber number,
                      bool secureMessaging);

    ByteVector d_sessionKey;
    uint16_t d_commandCounter = 0;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTAESCOMMANDS_HPP */

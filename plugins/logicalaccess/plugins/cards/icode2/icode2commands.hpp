/**
 * \file icode2commands.hpp
 * \brief iCode SLI, SLIX and SLIX2 commands.
 */

#ifndef LOGICALACCESS_ICODE2COMMANDS_HPP
#define LOGICALACCESS_ICODE2COMMANDS_HPP

#include <cstdint>
#include <memory>

#include <logicalaccess/plugins/cards/icode2/lla_cards_icode2_api.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693commands.hpp>

namespace logicalaccess
{
/**
 * \brief The NXP commands of the iCode chips (SL2S2602 data sheet, custom commands).
 *
 * All the chips have the EAS commands (setEAS, resetEAS, lockEAS and getEASSequence), the
 * other ones are for the SLIX2: getNXPSystemInformation tells what a chip supports. The
 * reader must be able to pass the commands (SpringCard, ACS ACR1552U).
 *
 * After a wrong password, the chip refuses everything until it leaves the reader. The
 * passwords are sent least significant byte first.
 */
class LLA_CARDS_ICODE2_API ICode2Commands
{
  public:
    enum PasswordType : unsigned char
    {
        PASSWORD_READ    = 0x01,
        PASSWORD_WRITE   = 0x02,
        PASSWORD_PRIVACY = 0x04,
        PASSWORD_DESTROY = 0x08,
        PASSWORD_EAS_AFI = 0x10
    };

    /** \brief The pages are the blocks before the protection pointer, and after it. */
    enum Protection : unsigned char
    {
        PROTECT_NONE       = 0x00,
        PROTECT_LOW_READ   = 0x01,
        PROTECT_LOW_WRITE  = 0x02,
        PROTECT_HIGH_READ  = 0x10,
        PROTECT_HIGH_WRITE = 0x20
    };

    struct NXPSystemInformation
    {
        unsigned char protectionPointer; /**< \brief The first block of the high page */
        unsigned char protection;        /**< \brief See Protection */
        unsigned char lockBits;          /**< \brief AFI, EAS, DSFID, protection */
        uint32_t features;               /**< \brief The features of the chip */
    };

    explicit ICode2Commands(std::shared_ptr<ISO15693Commands> commands);

    NXPSystemInformation getNXPSystemInformation();

    /**
     * \brief Get the originality signature: 32 bytes. It isn't verified.
     */
    ByteVector readSignature();

    /**
     * \brief Give a password to the card, until it leaves the reader.
     */
    void setPassword(PasswordType type, uint32_t password);

    /**
     * \brief Change a password. The current one must have been given with setPassword.
     */
    void changePassword(PasswordType type, uint32_t password);

    /**
     * \brief Lock a password: it can never be changed again. It must have been given with
     * setPassword.
     */
    void lockPassword(PasswordType type);

    /**
     * \brief Protect the memory with the read and write passwords. Both must have been given
     * with setPassword.
     * \param pointer The first block of the high page, 78 at most.
     * \param protection A combination of Protection.
     */
    void protectPages(unsigned char pointer, unsigned char protection);

    /**
     * \brief Lock the protection of the pages: it can never be changed again.
     */
    void lockPagesProtection(unsigned char pointer);

    /**
     * \brief Require both the read and write passwords. Can't be undone.
     */
    void enable64BitProtection();

    /** \brief Enable the anti-theft (EAS) mode. */
    void setEAS();

    /** \brief Disable the anti-theft (EAS) mode. */
    void resetEAS();

    /** \brief Lock the EAS mode in its current state. Can't be undone. */
    void lockEAS();

    /**
     * \brief Get the EAS sequence: 32 bytes. The card doesn't answer when the EAS mode is
     * disabled, which is an error for the reader.
     */
    ByteVector getEASSequence();

    void writeEASID(uint16_t id);

    /** \brief Require the EAS/AFI password to change the EAS mode. Can't be undone. */
    void protectEAS();

    /** \brief Require the EAS/AFI password to change the AFI. Can't be undone. */
    void protectAFI();

    uint16_t readCounter();

    void incrementCounter();

    /**
     * \brief Set the counter. The write password must have been given with setPassword.
     * \param value The value, except 1.
     * \param protectIncrement Require the read password to increment the counter.
     */
    void presetCounter(uint16_t value, bool protectIncrement);

    /**
     * \brief Make the card silent: it only answers to disablePrivacy.
     *
     * Most PC/SC readers can't see the card anymore once it left the field, and then can't
     * disable this mode. The card is lost if the password is.
     */
    void enablePrivacy(uint32_t password);

    /**
     * \brief End the privacy mode. No other iCode must be on the reader: the card doesn't
     * give its identifier in this mode.
     */
    void disablePrivacy(uint32_t password);

    /**
     * \brief Destroy the card. It will NEVER answer again.
     * \param password The destroy password. New cards all have the same: 0F0F0F0Fh.
     */
    void destroy(uint32_t password);

  private:
    ByteVector send(unsigned char command, const ByteVector &parameters = {},
                    bool option = false, bool addressed = true);

    /** \brief Get a password encrypted with a random number of the card. */
    ByteVector encryptPassword(uint32_t password, bool addressed = true);

    std::shared_ptr<ISO15693Commands> commands_;
};
}

#endif /* LOGICALACCESS_ICODE2COMMANDS_HPP */

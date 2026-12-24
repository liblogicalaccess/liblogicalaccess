/**
 * \file stmicrocommands.hpp
 * \brief Commands of the STMicroelectronics ISO 15693 chips.
 */

#ifndef LOGICALACCESS_STMICROCOMMANDS_HPP
#define LOGICALACCESS_STMICROCOMMANDS_HPP

#include <cstdint>
#include <memory>

#include <logicalaccess/plugins/cards/iso15693/iso15693commands.hpp>
#include <logicalaccess/plugins/cards/stmlri/lla_cards_stmlri_api.hpp>

namespace logicalaccess
{
/**
 * \brief The custom commands of the ST chips: ST25TV, ST25DV, M24LR and LRI2K.
 *
 * The same command code does something else on another chip. So the chip is identified first,
 * by its IC reference, and a command it doesn't have is refused without sending anything.
 *
 * The reader must be able to pass the commands (SpringCard, ACS ACR1552U). The passwords are
 * numbers, sent least significant byte first as the data sheets require.
 */
class LLA_CARDS_STMLRI_API STMicroCommands
{
  public:
    enum class Family
    {
        UNKNOWN,
        LRI2K,
        M24LR,      /**< \brief M24LR04E-R, M24LR16E-R, M24LR64E-R */
        ST25TV02K,  /**< \brief ST25TV512, ST25TV02K */
        ST25TV02KC, /**< \brief ST25TV512C, ST25TV02KC */
        ST25TV16KC, /**< \brief ST25TV16KC, ST25TV64KC */
        ST25DV,     /**< \brief ST25DV04K, 16K, 64K and their KC versions */
        ST25DV02K   /**< \brief ST25DV02K-W1, ST25DV02K-W2 */
    };

    explicit STMicroCommands(std::shared_ptr<ISO15693Commands> commands);

    /** \brief Get the family of the card. It is read once. */
    Family getFamily();

    /**
     * \brief Read a register of the configuration (Read Configuration).
     * \param address The pointer of the register. The ST25TV02KC family needs two bytes:
     * FID then PID. The M24LR have a single register: no address.
     * \param size The size of the register, see the data sheet.
     */
    ByteVector readConfiguration(const ByteVector &address, size_t size = 1);

    /**
     * \brief Write a register of the configuration (Write Configuration). The configuration
     * password must have been given with presentPassword. Not for the M24LR.
     *
     * A mistake can make the card unusable: some registers lock the other ones.
     * \param address See readConfiguration.
     * \param value The value, least significant byte first.
     */
    void writeConfiguration(const ByteVector &address, const ByteVector &value);

    /**
     * \brief Give a password to the card: it opens what the password protects, until
     * another one is given or the card leaves the reader.
     *
     * Not for the ST25TV02K: how to encrypt its passwords isn't public.
     * \param number The password number, 0 to 3. Their roles depend on the chip: the
     * configuration one is 0 on ST25TV02KC, ST25TV16KC and ST25DV, 3 on ST25DV02K.
     * \param password The password: 64 bits on ST25TV16KC and ST25DV, else 32 bits.
     * \param singleArea The card is configured with a single area: its password (number 1)
     * has 64 bits. For ST25TV02KC and ST25DV02K.
     */
    void presentPassword(unsigned char number, uint64_t password, bool singleArea = false);

    /**
     * \brief Change a password. The current one must have been given with presentPassword.
     * The card must not move: an interrupted write can lose the password.
     */
    void writePassword(unsigned char number, uint64_t password, bool singleArea = false);

    /** \brief Enable the anti-theft (EAS) mode. ST25TV02K only. */
    void setEAS();

    /** \brief Disable the anti-theft (EAS) mode. ST25TV02K only. */
    void resetEAS();

    /** \brief Lock the EAS mode and data. Can't be undone. ST25TV02K only. */
    void lockEAS();

    /** \brief Write the EAS identifier. ST25TV02K only. */
    void writeEASID(uint16_t id);

    /** \brief Write the kill password. LRI2K and ST25TV02K only. */
    void writeKillPassword(uint32_t password);

    /**
     * \brief Lock the kill password: it can never be changed again. LRI2K and ST25TV02K
     * only.
     */
    void lockKillPassword();

    /**
     * \brief Make the card silent, or discreet: it depends on its configuration. The card
     * can be lost if the password is, and a reader may not find it anymore. ST25TV02KC only.
     * \param password The privacy password (number 3).
     */
    void enablePrivacy(uint32_t password);

    /**
     * \brief End the silent or discreet mode. No other ST card must be on the reader: the
     * command is for all of them. ST25TV02KC only.
     */
    void disablePrivacy(uint32_t password);

    /**
     * \brief Kill the card. It will NEVER answer again. LRI2K, ST25TV02K and ST25TV02KC.
     * \param password The kill password. On ST25TV02KC, the configuration one.
     */
    void kill(uint32_t password);

  private:
    ByteVector send(unsigned char command, const ByteVector &parameters = {},
                    bool addressed = true);

    /** \brief Throw if the card isn't from one of these families. */
    void require(std::initializer_list<Family> families);

    /** \brief Get the bytes of a password for the card, encrypted if it needs it. */
    ByteVector passwordBytes(unsigned char number, uint64_t password, bool singleArea);

    /** \brief Encrypt the bytes of a password with a random number of the card. */
    ByteVector encrypt(ByteVector password, bool addressed = true);

    std::shared_ptr<ISO15693Commands> commands_;
    Family family_ = Family::UNKNOWN;
};
}

#endif /* LOGICALACCESS_STMICROCOMMANDS_HPP */

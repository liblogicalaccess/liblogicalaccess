/**
 * \file felicalitecommands.hpp
 * \brief Security features of the FeliCa Lite and FeliCa Lite-S.
 */

#ifndef LOGICALACCESS_FELICALITECOMMANDS_HPP
#define LOGICALACCESS_FELICALITECOMMANDS_HPP

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <logicalaccess/cards/tripledeskey.hpp>
#include <logicalaccess/plugins/cards/felica/felicacommands.hpp>

namespace logicalaccess
{
/**
 * \brief The card key, MAC and access rights of the FeliCa Lite, FeliCa Lite-S and FeliCa
 * Link in Lite-S mode. They only use the read and write commands of the FeliCa cards.
 *
 * The bytes of the card key are in the order of the CK block, as in the Sony manuals. Some
 * software (nfcpy) reverses each half of the key.
 *
 * The session is lost when the card leaves the reader: authenticate again.
 */
class LLA_CARDS_FELICA_API FeliCaLiteCommands
{
  public:
    /**
     * \brief The access rights (MC block). In the masks, the bit 0 is the block 0, and the
     * bit 14 is the subtraction register.
     */
    struct LLA_CARDS_FELICA_API Configuration
    {
        uint16_t writableBlocks;    /**< \brief The other ones are read-only, forever */
        bool configurationWritable; /**< \brief The rights of the blocks can be changed */
        bool systemWritable;        /**< \brief The card isn't issued yet: the key, ID and the
                                       two next options can be changed */
        bool ndef;                  /**< \brief Answer to the readers that look for NDEF */

        // FeliCa Lite-S only
        bool keyChangeWithMac;       /**< \brief The key can be changed after the issuance */
        uint16_t readAuthentication; /**< \brief authenticateReader is needed to read */
        uint16_t writeAuthentication; /**< \brief authenticateReader is needed to write */
        uint16_t writeMac;            /**< \brief writeWithMac is needed to write */
        bool authenticationWithMac;   /**< \brief The card checks the authentication of the
                                         reader. Without it, anybody can pretend. */
    };

    /**
     * \param commands The commands of the reader.
     * \param isLiteS The card is a FeliCa Lite-S.
     */
    FeliCaLiteCommands(std::shared_ptr<FeliCaCommands> commands, bool isLiteS);

    /**
     * \brief Get the type of a FeliCa card from its IC code.
     * \param commands The commands of the reader.
     * \param idm The identifier of the card.
     * \return "FeliCaLite", "FeliCaLiteS", or an empty string for the other cards.
     */
    static std::string readCardType(FeliCaCommands &commands, const ByteVector &idm);

    /**
     * \brief Check that the card knows the key, and open a session with it.
     */
    void authenticateCard(const std::shared_ptr<TripleDESKey> &key);

    /**
     * \brief Prove to the card that the reader knows the key (external authentication).
     * authenticateCard must have been called before. FeliCa Lite-S only.
     */
    void authenticateReader();

    /**
     * \brief Read blocks and check their MAC. authenticateCard must have been called before.
     * \param blocks The blocks, 3 at most.
     */
    ByteVector readWithMac(const std::vector<unsigned short> &blocks);

    /**
     * \brief Write a block with a MAC that the card checks. authenticateCard must have been
     * called before. FeliCa Lite-S only.
     * \param block The block: 0 to 14, or the key, key version and state ones.
     * \param data The 16 bytes to write.
     */
    void writeWithMac(unsigned short block, const ByteVector &data);

    /** \brief Get the version of the card key. */
    uint16_t getKeyVersion();

    /**
     * \brief Change the card key, check it, and open a session with it.
     *
     * The key is sent in clear: do it in a safe place. Once the card is issued, it is only
     * possible on a FeliCa Lite-S that has keyChangeWithMac, after authenticateCard.
     * \param key The new key.
     */
    void changeKey(const std::shared_ptr<TripleDESKey> &key);

    /** \brief Change the key and its version. */
    void changeKey(const std::shared_ptr<TripleDESKey> &key, uint16_t version);

    Configuration readConfiguration();

    /**
     * \brief Change the access rights. They apply when the card leaves the reader.
     *
     * What is closed can NEVER be opened again. Start from readConfiguration.
     */
    void writeConfiguration(const Configuration &configuration);

    /**
     * \brief Compute the session key from the card key and the random challenge.
     */
    static ByteVector computeSessionKey(const ByteVector &cardKey,
                                        const ByteVector &challenge);

    /**
     * \brief Compute a MAC, in the order of the MAC blocks.
     * \param sessionKey The session key. Its halves are swapped to write.
     * \param challenge The random challenge.
     * \param data The data, a multiple of 8 bytes.
     */
    static ByteVector computeMac(const ByteVector &sessionKey, const ByteVector &challenge,
                                 const ByteVector &data);

  private:
    ByteVector readBlock(unsigned short block);

    void changeKey(const std::shared_ptr<TripleDESKey> &key, const uint16_t *version);

    void requireSession() const;
    void requireLiteS() const;

    std::shared_ptr<FeliCaCommands> commands_;
    bool isLiteS_;
    ByteVector challenge_;
    ByteVector sessionKey_;
};
}

#endif /* LOGICALACCESS_FELICALITECOMMANDS_HPP */

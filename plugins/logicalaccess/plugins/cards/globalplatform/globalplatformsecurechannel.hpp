/**
 * \file globalplatformsecurechannel.hpp
 * \brief Secure channels of GlobalPlatform cards: SCP01, SCP02 and SCP03.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMSECURECHANNEL_HPP
#define LOGICALACCESS_GLOBALPLATFORMSECURECHANNEL_HPP

#include <logicalaccess/plugins/cards/globalplatform/globalplatformkey.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformtypes.hpp>

namespace logicalaccess
{
namespace globalplatform
{
/**
 * \brief The answer of the card to INITIALIZE UPDATE.
 */
struct LLA_CARDS_GLOBALPLATFORM_API ChannelStart
{
    /**
     * \brief Read the answer. Throws if the protocol is not supported.
     * \param protocols The ones that the card says, or nothing. The answer doesn't have
     * the options of SCP01 and SCP02.
     */
    explicit ChannelStart(const ByteVector &answer,
                          const std::vector<GlobalPlatformProtocol> &protocols =
                              std::vector<GlobalPlatformProtocol>());

    /**
     * \brief The size of the challenge to send to a card that has these protocols: 8
     * bytes, or 16 if it has SCP03 with MACs of 16 bytes.
     */
    static size_t
    getHostChallengeSize(const std::vector<GlobalPlatformProtocol> &protocols);

    ByteVector diversificationData;
    unsigned char keyVersion = 0;
    GlobalPlatformProtocol protocol;
    ByteVector sequenceCounter; /**< Only with SCP02 */
    ByteVector challenge;
    ByteVector cryptogram;
};

/**
 * \brief A secure channel: it protects the commands, and checks the answers. The session
 * keys are erased with it.
 */
class LLA_CARDS_GLOBALPLATFORM_API SecureChannel
{
  public:
    virtual ~SecureChannel() = default;

    SecureChannel()                                 = default;
    SecureChannel(const SecureChannel &)            = delete;
    SecureChannel &operator=(const SecureChannel &) = delete;

    /**
     * \brief Create the session keys, and check that the card has the same management
     * keys. Throws otherwise.
     * \param keys Ready to be used: their storage is bound, and they are diversified.
     */
    static std::unique_ptr<SecureChannel> create(const ChannelStart &start,
                                                 const ByteVector &hostChallenge,
                                                 const GlobalPlatformKeySet &keys);

    /**
     * \brief Get the EXTERNAL AUTHENTICATE command. The channel is open once the card
     * accepts it.
     */
    ByteVector authenticate(const GlobalPlatformChannelOptions &options);

    /**
     * \brief Get the protected command, usually in one part.
     *
     * If there are several, the card must accept each one before the next one is sent,
     * and only the answer to the last one is given to unwrap().
     * \param command CLA, INS, P1, P2, and the data without their length.
     * \param hasAnswer Whether the command can have an answer.
     * \param canSplit Whether the command can be sent in several parts if it is too long.
     */
    std::vector<ByteVector> wrap(const ByteVector &command, bool hasAnswer,
                                 bool canSplit = false);

    /**
     * \brief Check the answer to the last command, and get its data. The status is the
     * one of the card. Throws if the answer was changed: the channel must then be closed.
     */
    ByteVector unwrap(const ByteVector &answer, unsigned short status);

    /**
     * \brief Encrypt keys or other secrets with the DEK key.
     * \param data A number of whole blocks: see getSecretBlockSize().
     */
    virtual ByteVector encryptSecret(const ByteVector &data) const = 0;
    virtual size_t getSecretBlockSize() const                      = 0;

    /**
     * \brief The largest data of a command in one part.
     */
    size_t getMaxDataSize() const;

    /**
     * \brief The largest data of a command in several parts. The card can have a smaller
     * limit.
     */
    virtual size_t getMaxSplitDataSize() const;

  protected:
    virtual size_t getMacSize() const;
    virtual ByteVector getHostCryptogram() const = 0;
    /// Which protections the card has for its answers: bits of the security level.
    virtual unsigned char getAnswerLevel() const = 0;
    /// Add the MAC of a command, and encrypt its data if it is asked. The length has
    /// three bytes if it is more than 255.
    virtual ByteVector protect(ByteVector command, bool encrypt)              = 0;
    virtual ByteVector check(const ByteVector &answer, unsigned short status) = 0;

    unsigned char level_ = 0;
};
}
}

#endif /* LOGICALACCESS_GLOBALPLATFORMSECURECHANNEL_HPP */

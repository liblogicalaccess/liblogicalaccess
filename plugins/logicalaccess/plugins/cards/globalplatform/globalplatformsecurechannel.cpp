/**
 * \file globalplatformsecurechannel.cpp
 * \brief Secure channels of GlobalPlatform cards: SCP01, SCP02 and SCP03.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformsecurechannel.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>

#include <algorithm>
#include <functional>

namespace logicalaccess
{
namespace globalplatform
{
namespace
{
constexpr size_t DES_BLOCK      = 8;
constexpr size_t AES_BLOCK      = 16;
constexpr size_t MAC_SIZE       = 8;
constexpr size_t HEADER_SIZE    = 4;
constexpr size_t CHALLENGE_SIZE = 8;
constexpr size_t MAX_PART_SIZE  = 0xFF;
constexpr size_t MAX_SPLIT_SIZE = 0x7FFF;

// The security levels, as in EXTERNAL AUTHENTICATE.
constexpr unsigned char LEVEL_MAC            = 0x01;
constexpr unsigned char LEVEL_ENCRYPT        = 0x02;
constexpr unsigned char LEVEL_ANSWER_MAC     = 0x10;
constexpr unsigned char LEVEL_ANSWER_ENCRYPT = 0x20;

constexpr unsigned char CLA_GLOBALPLATFORM = 0x80;
constexpr unsigned char CLA_SECURED        = 0x04;
constexpr unsigned char P1_MORE_PARTS      = 0x80;
constexpr unsigned char INS_AUTHENTICATE   = 0x82;

// The most usual options, for the cards that don't say theirs.
constexpr unsigned char DEFAULT_SCP01_OPTION = 0x05;
constexpr unsigned char DEFAULT_SCP02_OPTION = 0x55;

constexpr unsigned char SCP03_LONG_MAC = 0x01;

void require(bool condition, const std::string &message)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException, message);
}

void append(ByteVector &data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
}

ByteVector join(const ByteVector &first, const ByteVector &second)
{
    ByteVector data = first;
    append(data, second);
    return data;
}

ByteVector firstBytes(const ByteVector &data, size_t size)
{
    return ByteVector(data.begin(), data.begin() + size);
}

/// Always add at least a byte.
ByteVector pad(ByteVector data, size_t blockSize)
{
    data.push_back(0x80);
    data.resize((data.size() + blockSize - 1) / blockSize * blockSize, 0x00);
    return data;
}

ByteVector unpad(ByteVector data)
{
    const auto last = std::find_if(data.rbegin(), data.rend(),
                                   [](unsigned char c) { return c != 0x00; });
    require(last != data.rend() && *last == 0x80,
            "Wrong padding in the answer of the card.");
    data.erase(std::prev(last.base()), data.end());
    return data;
}

bool isWithoutError(unsigned short status)
{
    const auto sw1 = status >> 8;
    return status == 0x9000 || sw1 == 0x62 || sw1 == 0x63;
}

/// Command with its length, that includes the one of the MAC to add. A long command is
/// computed as if it was sent in one part, with three bytes of length.
ByteVector prepare(const ByteVector &command, size_t extraSize)
{
    const size_t size = command.size() - HEADER_SIZE + extraSize;
    require(size <= 0xFFFF, "Too much data for a GlobalPlatform command.");
    ByteVector result = firstBytes(command, HEADER_SIZE);
    if (size > MAX_PART_SIZE)
    {
        result.push_back(0x00);
        result.push_back(static_cast<unsigned char>(size >> 8));
    }
    result.push_back(static_cast<unsigned char>(size));
    result.insert(result.end(), command.begin() + HEADER_SIZE, command.end());
    return result;
}

void checkCard(const ByteVector &expected, const ByteVector &received)
{
    require(expected == received,
            "The card doesn't have these management keys. It wasn't authenticated.");
}

/// A session key, erased with this object, even if the constructor of the channel throws.
class SessionKey
{
  public:
    SessionKey() = default;
    ~SessionKey()
    {
        security::secureZeroBuffer(value_);
    }

    SessionKey(const SessionKey &)            = delete;
    SessionKey &operator=(const SessionKey &) = delete;

    void set(ByteVector value)
    {
        value_ = std::move(value);
    }

    operator const ByteVector &() const
    {
        return value_;
    }

  private:
    ByteVector value_;
};

ByteVector encryptDES(const ByteVector &data, const ByteVector &key)
{
    return DESHelper::DESEncrypt(data, key, ByteVector(DES_BLOCK));
}

/// 3DES for all the blocks.
ByteVector getFullMac(const ByteVector &message, const ByteVector &key,
                      const ByteVector &iv)
{
    const auto encrypted = DESHelper::DESEncrypt(pad(message, DES_BLOCK), key, iv);
    return ByteVector(encrypted.end() - DES_BLOCK, encrypted.end());
}

/// Encrypt each block by itself. The storages only chain the blocks.
template <typename Encrypt>
ByteVector encryptBlocks(const ByteVector &data, const Encrypt &encrypt)
{
    require(data.size() % DES_BLOCK == 0, "Secrets have a number of whole blocks.");
    ByteVector result;
    result.reserve(data.size());
    for (size_t i = 0; i < data.size(); i += DES_BLOCK)
    {
        ByteVector block(data.begin() + i, data.begin() + i + DES_BLOCK);
        security::SecureZeroGuard guard{&block};
        auto encrypted = encrypt(block);
        security::SecureZeroGuard encryptedGuard{&encrypted};
        append(result, encrypted);
    }
    return result;
}

/// What SCP01 and SCP02 have in common: the MAC is the one of the data before their
/// encryption, and starts from the previous one.
class DESChannel : public SecureChannel
{
  public:
    size_t getSecretBlockSize() const override
    {
        return DES_BLOCK;
    }

  protected:
    explicit DESChannel(unsigned char option)
        : option_(option)
    {
    }

    /// Check the card. The session keys must be ready.
    void authenticateCard(const ByteVector &hostChallenge,
                          const ByteVector &cardChallenge, const ByteVector &cryptogram)
    {
        const ByteVector iv(DES_BLOCK);
        checkCard(getFullMac(join(hostChallenge, cardChallenge), encKey_, iv),
                  cryptogram);
        hostCryptogram_ = getFullMac(join(cardChallenge, hostChallenge), encKey_, iv);
    }

    ByteVector getHostCryptogram() const override
    {
        return hostCryptogram_;
    }

    ByteVector protect(ByteVector command, bool encrypt) override
    {
        command[0] |= CLA_SECURED;

        // The IV is the previous MAC, encrypted if the card wants it.
        ByteVector iv = mac_;
        if (iv.empty())
            iv.assign(DES_BLOCK, 0x00);
        else if (option_ & 0x10)
            iv = encryptIV(iv);
        mac_ = getMac(prepare(command, MAC_SIZE), iv);

        if (encrypt && command.size() > HEADER_SIZE)
        {
            const ByteVector plain(command.begin() + HEADER_SIZE, command.end());
            command.resize(HEADER_SIZE);
            append(command, encryptDES(padData(plain), encKey_));
        }
        return join(prepare(command, MAC_SIZE), mac_);
    }

    virtual ByteVector getMac(const ByteVector &message, const ByteVector &iv) const = 0;
    virtual ByteVector encryptIV(const ByteVector &iv) const                         = 0;
    virtual ByteVector padData(const ByteVector &data) const                         = 0;

    unsigned char option_;
    SessionKey encKey_;
    SessionKey macKey_;
    ByteVector mac_; /**< Of the last command */

  private:
    ByteVector hostCryptogram_;
};

class SCP01 : public DESChannel
{
  public:
    SCP01(const ChannelStart &start, const ByteVector &hostChallenge,
          const GlobalPlatformKeySet &keys)
        : DESChannel(start.protocol.option)
        , dek_(keys.dek)
    {
        require(option_ == 0x05 || option_ == 0x15,
                "This variant of the SCP01 protocol is not supported.");
        const auto &card = start.challenge;
        const auto &host = hostChallenge;
        ByteVector data(card.begin() + 4, card.end());
        data.insert(data.end(), host.begin(), host.begin() + 4);
        data.insert(data.end(), card.begin(), card.begin() + 4);
        data.insert(data.end(), host.begin() + 4, host.end());
        encKey_.set(encryptWithStorage(data, keys.enc));
        macKey_.set(encryptWithStorage(data, keys.mac));
        authenticateCard(host, card, start.cryptogram);
    }

    ByteVector encryptSecret(const ByteVector &data) const override
    {
        // Not a session key: its storage does it.
        return encryptWithStorage(data, dek_);
    }

    size_t getMaxSplitDataSize() const override
    {
        // There is a single byte for the length in the encrypted data.
        return 0xFF;
    }

  protected:
    unsigned char getAnswerLevel() const override
    {
        return 0;
    }

    ByteVector check(const ByteVector &answer, unsigned short) override
    {
        return answer;
    }

    ByteVector getMac(const ByteVector &message, const ByteVector &iv) const override
    {
        return getFullMac(message, macKey_, iv);
    }

    ByteVector encryptIV(const ByteVector &iv) const override
    {
        return encryptDES(iv, macKey_);
    }

    ByteVector padData(const ByteVector &data) const override
    {
        const auto result = join({static_cast<unsigned char>(data.size())}, data);
        return result.size() % DES_BLOCK == 0 ? result : pad(result, DES_BLOCK);
    }

  private:
    static ByteVector encryptWithStorage(const ByteVector &data,
                                         const std::shared_ptr<GlobalPlatformKey> &key)
    {
        return encryptBlocks(data,
                             [&key](const ByteVector &block)
                             {
                                 return key->getKeyStorage()->tripleDESEncrypt(
                                     block, ByteVector(DES_BLOCK), key);
                             });
    }

    std::shared_ptr<GlobalPlatformKey> dek_;
};

class SCP02 : public DESChannel
{
  public:
    SCP02(const ChannelStart &start, const ByteVector &hostChallenge,
          const GlobalPlatformKeySet &keys)
        : DESChannel(start.protocol.option)
    {
        // Three keys or one, explicit start and MAC of the modified command. The other
        // variants are not used by smart cards.
        require((option_ & 0x04) && !(option_ & 0x02),
                "This variant of the SCP02 protocol is not supported.");
        const auto derive = [&start](const std::shared_ptr<GlobalPlatformKey> &key,
                                     unsigned char constant)
        {
            ByteVector data = {0x01, constant};
            append(data, start.sequenceCounter);
            data.resize(16, 0x00);
            return key->getKeyStorage()->tripleDESEncrypt(data, ByteVector(DES_BLOCK),
                                                          key);
        };
        encKey_.set(derive(keys.enc, 0x82));
        macKey_.set(derive(keys.mac, 0x01));
        answerKey_.set(derive(keys.mac, 0x02));
        dekKey_.set(derive(keys.dek, 0x81));

        authenticateCard(hostChallenge, join(start.sequenceCounter, start.challenge),
                         start.cryptogram);
    }

    ByteVector encryptSecret(const ByteVector &data) const override
    {
        return encryptBlocks(data, [this](const ByteVector &block)
                             { return encryptDES(block, dekKey_); });
    }

  protected:
    unsigned char getAnswerLevel() const override
    {
        return (option_ & 0x20) ? LEVEL_ANSWER_MAC : 0;
    }

    ByteVector protect(ByteVector command, bool encrypt) override
    {
        command_          = prepare(command, 0);
        const auto result = DESChannel::protect(command, encrypt);
        if (answerMac_.empty())
            answerMac_ = mac_;
        return result;
    }

    ByteVector getMac(const ByteVector &message, const ByteVector &iv) const override
    {
        return getRetailMac(message, macKey_, iv);
    }

    ByteVector encryptIV(const ByteVector &iv) const override
    {
        return encryptDES(iv, simpleKey(macKey_));
    }

    ByteVector padData(const ByteVector &data) const override
    {
        return pad(data, DES_BLOCK);
    }

    ByteVector check(const ByteVector &answer, unsigned short status) override
    {
        const bool hasMac = answer.size() >= MAC_SIZE;
        require(hasMac || !isWithoutError(status), "The card didn't protect its answer.");
        const auto data =
            hasMac ? firstBytes(answer, answer.size() - MAC_SIZE) : ByteVector();

        auto message = command_;
        message.push_back(static_cast<unsigned char>(data.size()));
        append(message, data);
        message.push_back(static_cast<unsigned char>(status >> 8));
        message.push_back(static_cast<unsigned char>(status));
        answerMac_ = getRetailMac(message, answerKey_, answerMac_);
        require(!hasMac || std::equal(answerMac_.begin(), answerMac_.end(),
                                      answer.end() - MAC_SIZE),
                "The answer of the card was changed.");
        return data;
    }

  private:
    /// Simple DES is 3DES with twice the same key.
    static ByteVector simpleKey(const ByteVector &key)
    {
        const auto half = firstBytes(key, DES_BLOCK);
        return join(half, half);
    }

    /// Simple DES, except for the last block.
    static ByteVector getRetailMac(const ByteVector &message, const ByteVector &key,
                                   const ByteVector &iv)
    {
        const auto data     = pad(message, DES_BLOCK);
        const auto lastPart = data.end() - DES_BLOCK;
        ByteVector chaining = iv;
        if (data.size() > DES_BLOCK)
        {
            const auto encrypted = DESHelper::DESEncrypt(
                ByteVector(data.begin(), lastPart), simpleKey(key), iv);
            chaining.assign(encrypted.end() - DES_BLOCK, encrypted.end());
        }
        return DESHelper::DESEncrypt(ByteVector(lastPart, data.end()), key, chaining);
    }

    SessionKey answerKey_;
    SessionKey dekKey_;
    ByteVector answerMac_; /**< Of the last answer, first the one of the authentication */
    ByteVector command_;   /**< The last one, without protection */
};

class SCP03 : public SecureChannel
{
  public:
    SCP03(const ChannelStart &start, const ByteVector &hostChallenge,
          const GlobalPlatformKeySet &keys)
        : option_(start.protocol.option)
        , macSize_(start.challenge.size())
        , dek_(keys.dek)
        , chaining_(AES_BLOCK, 0x00)
        , counter_(AES_BLOCK, 0x00)
    {
        const auto context = join(hostChallenge, start.challenge);

        const auto deriveKey = [&context](const std::shared_ptr<GlobalPlatformKey> &key,
                                          unsigned char constant)
        {
            return derive([&key](const ByteVector &data)
                          { return AESCryptoService().aes_cmac(data, key); }, constant,
                          context, key->getLength());
        };
        encKey_.set(deriveKey(keys.enc, 0x04));
        macKey_.set(deriveKey(keys.mac, 0x06));
        answerKey_.set(deriveKey(keys.mac, 0x07));

        const auto getCryptogram = [this, &context](unsigned char constant)
        {
            return derive([this](const ByteVector &data)
                          { return getMac(data, macKey_); }, constant, context, macSize_);
        };
        checkCard(getCryptogram(0x00), start.cryptogram);
        hostCryptogram_ = getCryptogram(0x01);
    }

    ByteVector encryptSecret(const ByteVector &data) const override
    {
        require(data.size() % AES_BLOCK == 0, "Secrets have a number of whole blocks.");
        // Not a session key: its storage does it.
        return AESCryptoService().aes_encrypt(data, ByteVector(AES_BLOCK), dek_);
    }

    size_t getSecretBlockSize() const override
    {
        return AES_BLOCK;
    }

  protected:
    size_t getMacSize() const override
    {
        return macSize_;
    }

    ByteVector getHostCryptogram() const override
    {
        return hostCryptogram_;
    }

    unsigned char getAnswerLevel() const override
    {
        if ((option_ & 0x60) == 0x60)
            return LEVEL_ANSWER_MAC | LEVEL_ANSWER_ENCRYPT;
        return (option_ & 0x20) ? LEVEL_ANSWER_MAC : 0;
    }

    ByteVector protect(ByteVector command, bool encrypt) override
    {
        // For each command, even without data. Not for the authentication.
        if (level_ != 0)
        {
            for (size_t i = counter_.size(); i-- > 0 && ++counter_[i] == 0;)
                ;
        }

        if (encrypt && command.size() > HEADER_SIZE)
        {
            const ByteVector plain(command.begin() + HEADER_SIZE, command.end());
            command.resize(HEADER_SIZE);
            append(command, AESHelper::AESEncrypt(pad(plain, AES_BLOCK), encKey_,
                                                  getIV(counter_)));
        }
        command[0] |= CLA_SECURED;
        command   = prepare(command, macSize_);
        chaining_ = getMac(join(chaining_, command), macKey_);
        return join(command, firstBytes(chaining_, macSize_));
    }

    ByteVector check(const ByteVector &answer, unsigned short status) override
    {
        // The errors are not protected.
        if (!isWithoutError(status))
            return answer;

        require(answer.size() >= macSize_, "The card didn't protect its answer.");
        const auto data = firstBytes(answer, answer.size() - macSize_);
        auto message    = join(chaining_, data);
        message.push_back(static_cast<unsigned char>(status >> 8));
        message.push_back(static_cast<unsigned char>(status));
        const auto mac = getMac(message, answerKey_);
        require(std::equal(answer.end() - macSize_, answer.end(), mac.begin()),
                "The answer of the card was changed.");
        if (!(level_ & LEVEL_ANSWER_ENCRYPT) || data.empty())
            return data;

        require(data.size() % AES_BLOCK == 0, "Wrong length of the answer of the card.");
        auto counter = counter_;
        counter[0]   = 0x80;
        return unpad(AESHelper::AESDecrypt(data, encKey_, getIV(counter)));
    }

  private:
    using Mac = std::function<ByteVector(const ByteVector &)>;

    static ByteVector getMac(const ByteVector &message, const ByteVector &key)
    {
        return openssl::CMACCrypto::aesCmac(
            message, [&key](const ByteVector &data, const ByteVector &iv)
            { return AESHelper::AESEncrypt(data, key, iv); });
    }

    static ByteVector derive(const Mac &mac, unsigned char constant,
                             const ByteVector &context, size_t size)
    {
        ByteVector result;
        // Without this, the bytes would stay in memory when the result grows.
        result.reserve(2 * AES_BLOCK);
        for (unsigned char i = 1; result.size() < size; ++i)
        {
            ByteVector data(11, 0x00);
            append(data, {constant, 0x00, static_cast<unsigned char>(size * 8 >> 8),
                          static_cast<unsigned char>(size * 8), i});
            append(data, context);
            auto part = mac(data);
            security::SecureZeroGuard guard{&part};
            append(result, part);
        }
        std::fill(result.begin() + size, result.end(), static_cast<unsigned char>(0x00));
        result.resize(size);
        return result;
    }

    ByteVector getIV(const ByteVector &counter) const
    {
        return AESHelper::AESEncrypt(counter, encKey_, ByteVector(AES_BLOCK));
    }

    unsigned char option_;
    size_t macSize_; /**< Also the one of the challenges and of the cryptograms */
    std::shared_ptr<GlobalPlatformKey> dek_;
    SessionKey encKey_;
    SessionKey macKey_;
    SessionKey answerKey_;
    ByteVector hostCryptogram_;
    ByteVector chaining_; /**< The whole MAC of the last command */
    ByteVector counter_;
};
}

ChannelStart::ChannelStart(const ByteVector &answer,
                           const std::vector<GlobalPlatformProtocol> &protocols)
{
    require(answer.size() >= 12, "Unexpected answer of the card to INITIALIZE UPDATE.");
    diversificationData = firstBytes(answer, 10);
    keyVersion          = answer[10];
    protocol.number     = answer[11];

    size_t offset   = 12;
    const auto read = [&answer, &offset](size_t size)
    {
        require(size <= answer.size() - offset,
                "Unexpected answer of the card to INITIALIZE UPDATE.");
        const auto begin = answer.begin() + offset;
        offset += size;
        return ByteVector(begin, begin + size);
    };
    size_t size = CHALLENGE_SIZE;
    if (protocol.number == 3)
    {
        protocol.option = read(1)[0];
        size            = getHostChallengeSize({protocol});
        challenge       = read(size);
    }
    else
    {
        require(protocol.number == 1 || protocol.number == 2,
                "The card uses the secure channel protocol " +
                    std::to_string(protocol.number) + ", only 1, 2 and 3 are supported.");
        const bool isSCP01 = protocol.number == 1;
        protocol.option    = isSCP01 ? DEFAULT_SCP01_OPTION : DEFAULT_SCP02_OPTION;
        const auto known   = std::find_if(protocols.begin(), protocols.end(),
                                          [this](const GlobalPlatformProtocol &item)
                                          { return item.number == protocol.number; });
        if (known != protocols.end())
            protocol.option = known->option;
        if (!isSCP01)
            sequenceCounter = read(2);
        challenge = read(isSCP01 ? CHALLENGE_SIZE : 6);
    }
    cryptogram = read(size);
}

size_t
ChannelStart::getHostChallengeSize(const std::vector<GlobalPlatformProtocol> &protocols)
{
    const bool isLong = std::any_of(
        protocols.begin(), protocols.end(), [](const GlobalPlatformProtocol &item)
        { return item.number == 3 && (item.option & SCP03_LONG_MAC) != 0; });
    return isLong ? 2 * CHALLENGE_SIZE : CHALLENGE_SIZE;
}

std::unique_ptr<SecureChannel> SecureChannel::create(const ChannelStart &start,
                                                     const ByteVector &hostChallenge,
                                                     const GlobalPlatformKeySet &keys)
{
    require(hostChallenge.size() == ChannelStart::getHostChallengeSize({start.protocol}),
            "The card uses MACs of another size than the challenge that it accepted.");
    const bool isAES = start.protocol.number == 3;
    for (const auto &key : {keys.enc, keys.mac, keys.dek})
    {
        require(key && key->getKeyStorage(), "A management key is missing.");
        require(key->isAES() == isAES, isAES ? "The card needs AES management keys."
                                             : "The card needs 3DES management keys.");
    }
    if (isAES)
        return std::make_unique<SCP03>(start, hostChallenge, keys);
    if (start.protocol.number == 1)
        return std::make_unique<SCP01>(start, hostChallenge, keys);
    return std::make_unique<SCP02>(start, hostChallenge, keys);
}

ByteVector SecureChannel::authenticate(const GlobalPlatformChannelOptions &options)
{
    unsigned char level = LEVEL_MAC;
    if (options.encryptCommands)
        level |= LEVEL_ENCRYPT;
    if (options.protectAnswers)
    {
        level |= getAnswerLevel();
        // The answers can't be more protected than the commands.
        if (!options.encryptCommands)
            level &= static_cast<unsigned char>(~LEVEL_ANSWER_ENCRYPT);
    }

    ByteVector command = {CLA_GLOBALPLATFORM, INS_AUTHENTICATE, level, 0x00};
    append(command, getHostCryptogram());
    auto result = protect(command, false);
    level_      = level;
    return result;
}

std::vector<ByteVector> SecureChannel::wrap(const ByteVector &command, bool hasAnswer,
                                            bool canSplit)
{
    require(level_ != 0 && command.size() >= HEADER_SIZE,
            "The secure channel is not open.");
    require(command.size() - HEADER_SIZE <=
                (canSplit ? (std::max)(getMaxDataSize(), getMaxSplitDataSize())
                          : getMaxDataSize()),
            "Too much data for a GlobalPlatform command.");
    const auto result = protect(command, (level_ & LEVEL_ENCRYPT) != 0);

    std::vector<ByteVector> parts;
    if (result.size() <= HEADER_SIZE + 1 + MAX_PART_SIZE)
        parts.push_back(result);
    else
    {
        const size_t begin = HEADER_SIZE + 3;
        for (size_t i = begin; i < result.size(); i += MAX_PART_SIZE)
        {
            const size_t size = (std::min)(MAX_PART_SIZE, result.size() - i);
            auto part         = firstBytes(result, HEADER_SIZE);
            if (i + size < result.size())
                part[2] |= P1_MORE_PARTS;
            part.push_back(static_cast<unsigned char>(size));
            part.insert(part.end(), result.begin() + i, result.begin() + i + size);
            parts.push_back(part);
        }
    }
    // A protected answer is never empty.
    if (hasAnswer || (level_ & LEVEL_ANSWER_MAC))
        parts.back().push_back(0x00);
    return parts;
}

ByteVector SecureChannel::unwrap(const ByteVector &answer, unsigned short status)
{
    return (level_ & LEVEL_ANSWER_MAC) ? check(answer, status) : answer;
}

size_t SecureChannel::getMaxDataSize() const
{
    const size_t size = 0xFF - getMacSize();
    if (!(level_ & LEVEL_ENCRYPT))
        return size;
    // The encrypted data have a number of whole blocks, with at least a byte of padding.
    return size / getSecretBlockSize() * getSecretBlockSize() - 1;
}

size_t SecureChannel::getMaxSplitDataSize() const
{
    return MAX_SPLIT_SIZE;
}

size_t SecureChannel::getMacSize() const
{
    return MAC_SIZE;
}
}
}

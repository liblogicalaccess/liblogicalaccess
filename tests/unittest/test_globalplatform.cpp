#include <gtest/gtest.h>

#include <logicalaccess/bertlv.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/cards/readermemorykeystorage.hpp>
#include <logicalaccess/cards/tpmkeystorage.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformappletservice.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformchip.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformkeydiversification.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformoperations.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformtoken.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/globalplatformiso7816commands.hpp>

#include <boost/property_tree/ptree.hpp>

#include <algorithm>
#include <map>

using namespace logicalaccess;
using bertlv::encodeTLV;

namespace
{
ByteVector hex(const std::string &data)
{
    return data.empty() ? ByteVector() : BufferHelper::fromHexString(data);
}

ByteVector join(std::initializer_list<ByteVector> parts)
{
    ByteVector result;
    for (const auto &part : parts)
        result.insert(result.end(), part.begin(), part.end());
    return result;
}

ByteVector sub(const ByteVector &data, size_t offset, size_t size = 0xFFFFFF)
{
    size = (std::min)(size, data.size() - offset);
    return ByteVector(data.begin() + offset, data.begin() + offset + size);
}

const std::string TEST_KEY    = "404142434445464748494A4B4C4D4E4F";
const ByteVector MAIN_DOMAIN  = {0xA0, 0x00, 0x00, 0x01, 0x51, 0x00, 0x00, 0x00};
const ByteVector PACKAGE      = {0xF0, 0x01, 0x02, 0x03, 0x04};
const ByteVector APPLET       = {0xF0, 0x01, 0x02, 0x03, 0x04, 0x01};
const ByteVector OTHER_APPLET = {0xF0, 0x01, 0x02, 0x03, 0x04, 0x02};
const ByteVector CARD_DATA = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09};

/// As in a command, with three bytes if it is sent in several parts.
ByteVector lengthOf(size_t size)
{
    if (size < 256)
        return {static_cast<unsigned char>(size)};
    return {0, static_cast<unsigned char>(size >> 8), static_cast<unsigned char>(size)};
}

/// Read data with their length, and move to the next ones.
ByteVector readField(const ByteVector &data, size_t &offset)
{
    size_t size = data.at(offset++);
    if (size == 0x81)
        size = data.at(offset++);
    else if (size == 0x82)
    {
        size = data.at(offset) << 8 | data.at(offset + 1);
        offset += 2;
    }
    if (size > data.size() - offset)
        throw std::runtime_error("Card: wrong length");
    offset += size;
    return sub(data, offset - size, size);
}

ByteVector unpad(const ByteVector &data)
{
    size_t size = data.size();
    while (size > 0 && data[size - 1] == 0x00)
        --size;
    if (size == 0 || data[size - 1] != 0x80)
        throw std::runtime_error("Card: wrong padding");
    return sub(data, 0, size - 1);
}

ByteVector pad(ByteVector data, size_t block)
{
    data.push_back(0x80);
    while (data.size() % block != 0)
        data.push_back(0x00);
    return data;
}

/// A card with a security domain. It checks the commands, and keeps what it is told.
class Card : public ISO7816ReaderCardAdapter
{
  public:
    explicit Card(int protocol, unsigned char option,
                  const ByteVector &key = hex(TEST_KEY))
        : optionInAnswer(option)
        , protocol_(protocol)
        , option_(option)
        , macSize_(protocol == 3 && (option & 0x01) ? 16 : 8)
        , keys(3, key)
    {
    }

    using ISO7816ReaderCardAdapter::sendAPDUCommand;

    ISO7816Response sendAPDUCommand(const ByteVector &apdu) override
    {
        if (disconnected)
            throw CardException("The card was removed");
        if (apdu[1] == 0xC0)
            return ISO7816Response(pending_, 0x90, 0x00);
        ++received;
        instructions.push_back(apdu[1]);

        const size_t length = apdu.size() > 5 ? apdu[4] : 0;
        ByteVector command  = join({sub(apdu, 0, 4), sub(apdu, 5, length)});
        if (apdu.size() <= 5)
            command.resize(4);
        unsigned short status = 0x9000;
        ByteVector answer;
        const bool isSecured = (apdu[0] & 0x04) != 0 && apdu[1] != 0x82;
        if (isSecured)
        {
            const bool canHaveParts =
                apdu[1] == 0xE6 || apdu[1] == 0xE4 || apdu[1] == 0xD8;
            if (canHaveParts && (apdu[2] & 0x80))
            {
                EXPECT_EQ(260U, apdu.size()) << "A whole part, without expected answer";
                if (refuseParts)
                    return ISO7816Response({}, 0x6A, 0x86);
                parts_ = join({parts_, sub(command, 4)});
                return ISO7816Response({}, 0x90, 0x00);
            }
            command = unwrap(join({sub(command, 0, 4), parts_, sub(command, 4)}));
            parts_.clear();
        }
        answer = process(command, status);
        if (isSecured)
            answer = wrap(answer, status);
        if (damageAnswers && isSecured)
            answer[0] ^= 1;

        if (useGetResponse && !answer.empty() && status == 0x9000)
        {
            pending_ = answer;
            return ISO7816Response({}, 0x61, static_cast<unsigned char>(answer.size()));
        }
        return ISO7816Response(answer, static_cast<unsigned char>(status >> 8),
                               static_cast<unsigned char>(status));
    }

    std::map<unsigned char, unsigned short>
        errors; /**< Forced status of an instruction */
    std::map<unsigned short, ByteVector> data;
    bool disconnected   = false;
    bool useGetResponse = false;
    bool damageAnswers  = false;
    bool refuseParts    = false;
    int received        = 0;
    unsigned char optionInAnswer; /**< Of SCP03. Usually the real one */
    ByteVector instructions;
    unsigned char level = 0;

  private:
    int protocol_;
    unsigned char option_;
    size_t macSize_;

  public:
    std::vector<ByteVector> keys; /**< ENC, MAC, DEK */
    unsigned char keyVersion = 0x20;

    std::vector<ByteVector> commands; /**< The ones received in the secure channel */
    ByteVector loadedPackage;
    std::vector<ByteVector> packages = {hex("A0000000620001")};
    std::vector<ByteVector> applets;
    ByteVector lockedApplet;
    ByteVector storedData;

    // Delegated management
    bool needsToken = false;
    ByteVector tokenKey;   /**< Public key, or AES key */
    ByteVector receiptKey; /**< Private key, or AES key. No receipt without it */
    unsigned char receiptCounter = 0;

  private:
    /// Check the token and take it out of the command. What it signs is written again.
    bool checkToken(ByteVector &command)
    {
        size_t end = 4;
        ByteVector token;
        if (command[1] == 0xE4)
        {
            for (const auto &item : bertlv::parseTLV(sub(command, 4)))
            {
                if (item.tag == 0x9E)
                    token = item.value;
                else
                    end += item.encoded.size();
            }
        }
        else
        {
            for (int i = 0; i < (command[2] == 0x02 ? 4 : 5); ++i)
                readField(command, end);
            size_t offset = end;
            token         = readField(command, offset);
            EXPECT_EQ(command.size(), offset);
        }
        command.resize(end);
        if (!needsToken)
            return token.empty();
        const auto message =
            join({sub(command, 2, 2), lengthOf(end - 4), sub(command, 4)});
        if (tokenKey.size() == 65)
            return p256::verify(tokenKey, openssl::SHA256Hash(message), token);
        return token == cmac(message, tokenKey);
    }

    ByteVector confirm(std::initializer_list<ByteVector> aids)
    {
        if (!needsToken || receiptKey.empty())
            return {0x00};
        const auto data = join({{2, 0, ++receiptCounter}, {4}, hex("C1C2C3C4")});
        auto message    = data;
        for (const auto &aid : aids)
            message = join({message, {static_cast<unsigned char>(aid.size())}, aid});
        const auto signature = receiptKey.size() == 32
                                   ? p256::sign(receiptKey, openssl::SHA256Hash(message))
                                   : cmac(message, receiptKey);
        const auto content =
            join({{static_cast<unsigned char>(signature.size())}, signature, data});
        return join({{static_cast<unsigned char>(content.size())}, content});
    }

    ByteVector install(const ByteVector &command, unsigned short &status)
    {
        std::vector<ByteVector> fields;
        for (size_t offset = 4; offset < command.size();)
            fields.push_back(readField(command, offset));
        switch (command[2])
        {
        case 0x02:
            loadedPackage.clear();
            loadedHash_ = fields[2];
            loadDomain_ = fields[1].empty() ? MAIN_DOMAIN : fields[1];
            return {0x00};
        case 0x0C: applets.push_back(fields[2]); return confirm({fields[0], fields[2]});
        case 0x10: return confirm({MAIN_DOMAIN, fields[2], fields[0]});
        case 0x20: return {0x00};
        default: status = 0x6A86; return {};
        }
    }

    ByteVector load(const ByteVector &command, unsigned short &status)
    {
        loadedPackage = join({loadedPackage, sub(command, 4)});
        if (command[2] != 0x80)
            return {0x00};
        const auto content = bertlv::parseTLV(loadedPackage).at(0).value;
        const auto hash    = loadedHash_.size() == 20 ? openssl::SHA1Hash(content)
                                                      : openssl::SHA256Hash(content);
        if (needsToken ? hash != loadedHash_ : !loadedHash_.empty())
        {
            status = 0x6A80;
            return {};
        }
        packages.push_back(PACKAGE);
        return confirm({PACKAGE, loadDomain_});
    }

    ByteVector process(const ByteVector &command, unsigned short &status)
    {
        const auto ins = command[1];
        if (errors.count(ins))
        {
            status = errors[ins];
            return {};
        }
        const auto body = sub(command, 4);
        switch (ins)
        {
        case 0xA4:
            if (body == hex("A000000167413000FF"))
            {
                status = 0x6A82;
                return data[0x0001];
            }
            return encodeTLV(0x6F, join({encodeTLV(0x84, MAIN_DOMAIN), hex("A500")}));
        case 0xCA:
        {
            const auto item =
                data.find(static_cast<unsigned short>(command[2] << 8 | command[3]));
            if (item != data.end())
                return item->second;
            status = 0x6A88;
            return {};
        }
        case 0x50: return start(command[2], body, status);
        case 0x82: authenticate(command, status); return {};
        default: break;
        }

        if (level == 0)
        {
            status = 0x6985;
            return {};
        }
        commands.push_back(command);
        switch (ins)
        {
        case 0xE6:
        case 0xE4:
        {
            auto content = command;
            if (!(command[1] == 0xE6 && command[2] == 0x20) && !checkToken(content))
            {
                status = 0x6A80;
                return {};
            }
            if (ins == 0xE6)
                return install(content, status);
            packages.pop_back();
            return confirm({bertlv::parseTLV(sub(content, 4)).at(0).value});
        }
        case 0xE8: return load(command, status);
        case 0xF0: lockedApplet = command[3] ? body : ByteVector(); return {};
        case 0xE2: storedData = join({storedData, body}); return {};
        case 0xF2: return list(command, status);
        case 0xD8: return putKey(command, status);
        default: status = 0x6D00; return {};
        }
    }

    ByteVector list(const ByteVector &command, unsigned short &status) const
    {
        if (command[2] == 0x80)
            return entry(MAIN_DOMAIN, 0x0F, "9EFE80");
        if (command[2] == 0x10)
        {
            status = 0x6A86;
            return {};
        }
        const auto &content = command[2] == 0x20 ? packages : applets;
        // One for each command.
        const size_t index = command[3] == 0x03 ? 1 : 0;
        if (index >= content.size())
        {
            status = 0x6A88;
            return {};
        }
        if (index + 1 < content.size())
            status = 0x6310;
        return entry(content[index], content[index] == lockedApplet ? 0x87 : 0x07,
                     "000000");
    }

    static ByteVector entry(const ByteVector &aid, unsigned char state,
                            const std::string &rights)
    {
        return encodeTLV(0xE3, join({encodeTLV(0x4F, aid), encodeTLV(0x9F70, {state}),
                                     encodeTLV(0xC5, hex(rights))}));
    }

    ByteVector putKey(const ByteVector &command, unsigned short &status)
    {
        ByteVector answer = {command[4]};
        size_t offset     = 5;
        std::vector<ByteVector> newKeys;
        if (command[3] == 0x01 && command[5] == 0xB0)
        {
            EXPECT_EQ(0x70, command[4]);
            EXPECT_EQ(hex("F0010000"), sub(command, 72));
            tokenKey = sub(command, 7, 65);
            return answer;
        }
        for (int i = 0; i < (command[3] == 0x01 ? 1 : 3); ++i)
        {
            const bool isAES = command[offset] == 0x88;
            size_t size      = command[offset + 1];
            size_t keySize   = size;
            offset += 2;
            if (isAES)
            {
                keySize = command[offset++];
                --size;
            }
            auto value = decryptSecret(sub(command, offset, size));
            value.resize(keySize);
            offset += size;
            auto kcv =
                isAES ? AESHelper::AESEncrypt(ByteVector(16, 1), value, ByteVector(16))
                      : DESHelper::DESEncrypt(ByteVector(8), value, ByteVector(8));
            kcv.resize(3);
            if (join({{3}, kcv}) != sub(command, offset, 4))
            {
                status = 0x6982;
                return {};
            }
            offset += 4;
            answer = join({answer, kcv});
            newKeys.push_back(value);
        }
        EXPECT_EQ(command.size(), offset);
        if (newKeys.size() == 1)
        {
            (command[4] == 0x70 ? tokenKey : receiptKey) = newKeys[0];
            return answer;
        }
        keys       = newKeys;
        keyVersion = command[4];
        if (wrongConfirmation)
            answer.back() ^= 1;
        return answer;
    }

    ByteVector decryptSecret(const ByteVector &secret) const
    {
        if (protocol_ == 3)
            return AESHelper::AESDecrypt(secret, keys[2], ByteVector(16));
        ByteVector result;
        const auto &key = protocol_ == 1 ? keys[2] : session_[3];
        for (size_t i = 0; i < secret.size(); i += 8)
            result = join(
                {result, DESHelper::DESDecrypt(sub(secret, i, 8), key, ByteVector(8))});
        return result;
    }

    ByteVector start(unsigned char version, const ByteVector &hostChallenge,
                     unsigned short &status)
    {
        level = 0;
        if (version != 0 && version != keyVersion)
        {
            status = 0x6A88;
            return {};
        }
        if (hostChallenge.size() != macSize_)
        {
            status = 0x6700;
            return {};
        }
        session_.clear();
        mac_.assign(protocol_ == 3 ? 16 : 8, 0x00);
        counter_.assign(16, 0x00);
        const auto header = join({CARD_DATA, {keyVersion}});
        if (protocol_ == 3)
        {
            const auto context =
                join({hostChallenge,
                      sub(hex("A1A2A3A4A5A6A7A8A9AAABACADAEAFA0"), 0, macSize_)});
            for (const auto constant : {4, 6, 7})
                session_.push_back(derive(keys[constant == 4 ? 0 : 1], constant, context,
                                          keys[0].size()));
            expected_ = derive(session_[1], 1, context, macSize_);
            return join({header,
                         {0x03, optionInAnswer},
                         sub(context, macSize_),
                         derive(session_[1], 0, context, macSize_),
                         hex("000005")});
        }
        const auto cryptogram = [this](const ByteVector &input)
        {
            const auto encrypted =
                DESHelper::DESEncrypt(pad(input, 8), session_[0], ByteVector(8));
            return sub(encrypted, encrypted.size() - 8);
        };
        if (protocol_ == 1)
        {
            const ByteVector challenge = hex("B1B2B3B4B5B6B7B8");
            for (const auto &key : {keys[0], keys[1]})
                session_.push_back(
                    join({DESHelper::DESEncrypt(
                              join({sub(challenge, 4), sub(hostChallenge, 0, 4)}), key,
                              ByteVector(8)),
                          DESHelper::DESEncrypt(
                              join({sub(challenge, 0, 4), sub(hostChallenge, 4)}), key,
                              ByteVector(8))}));
            expected_ = cryptogram(join({challenge, hostChallenge}));
            return join({header,
                         {0x01},
                         challenge,
                         cryptogram(join({hostChallenge, challenge}))});
        }
        const ByteVector sequence               = {0x00, 0x2A};
        const ByteVector challenge              = hex("B1B2B3B4B5B6");
        const std::pair<int, int> derivations[] = {
            {0, 0x82}, {1, 0x01}, {1, 0x02}, {2, 0x81}};
        for (const auto &item : derivations)
        {
            auto input =
                join({{0x01, static_cast<unsigned char>(item.second)}, sequence});
            input.resize(16);
            session_.push_back(
                DESHelper::DESEncrypt(input, keys[item.first], ByteVector(8)));
        }
        expected_ = cryptogram(join({sequence, challenge, hostChallenge}));
        return join({header,
                     {0x02},
                     sequence,
                     challenge,
                     cryptogram(join({hostChallenge, sequence, challenge}))});
    }

    void authenticate(const ByteVector &command, unsigned short &status)
    {
        const auto length  = static_cast<unsigned char>(2 * macSize_);
        ByteVector secured = join({sub(command, 0, 4), {length}, sub(command, 4)});
        checkMac(secured);
        answerMac_ = mac_;
        if (sub(command, 4, macSize_) != expected_)
        {
            status = 0x6300;
            return;
        }
        level = command[2];
    }

    static ByteVector derive(const ByteVector &key, int constant,
                             const ByteVector &context, size_t size)
    {
        ByteVector result;
        for (unsigned char i = 1; result.size() < size; ++i)
            result = join({result, cmac(join({ByteVector(11),
                                              {static_cast<unsigned char>(constant), 0,
                                               static_cast<unsigned char>(size >> 5),
                                               static_cast<unsigned char>(size << 3), i},
                                              context}),
                                        key)});
        return sub(result, 0, size);
    }

    static ByteVector cmac(const ByteVector &message, const ByteVector &key)
    {
        return openssl::CMACCrypto::cmac(key, "aes", message, {});
    }

    static ByteVector retailMac(const ByteVector &message, const ByteVector &key,
                                ByteVector iv, bool isFull = false)
    {
        const auto left = join({sub(key, 0, 8), sub(key, 0, 8)});
        const auto data = pad(message, 8);
        for (size_t i = 0; i < data.size(); i += 8)
            iv = DESHelper::DESEncrypt(sub(data, i, 8),
                                       !isFull && i + 8 < data.size() ? left : key, iv);
        return iv;
    }

    /// Check a command without encryption, or after its decryption with 3DES.
    void checkMac(const ByteVector &apdu)
    {
        const auto message = sub(apdu, 0, apdu.size() - macSize_);
        if (protocol_ == 3)
            mac_ = cmac(join({mac_, message}), session_[1]);
        else
        {
            const auto key = session_[1];
            auto iv        = mac_;
            if (iv != ByteVector(8) && (option_ & 0x10))
                iv = DESHelper::DESEncrypt(
                    iv, protocol_ == 1 ? key : join({sub(key, 0, 8), sub(key, 0, 8)}),
                    ByteVector(8));
            mac_ = retailMac(message, key, iv, protocol_ == 1);
        }
        if (sub(mac_, 0, macSize_) != sub(apdu, apdu.size() - macSize_))
            throw std::runtime_error("Card: wrong MAC");
    }

    /// Get the command. Both are without their length.
    ByteVector unwrap(const ByteVector &secured)
    {
        const auto header      = sub(secured, 0, 4);
        const auto length      = lengthOf(secured.size() - 4);
        const auto apdu        = join({header, length, sub(secured, 4)});
        auto content           = sub(secured, 4, secured.size() - 4 - macSize_);
        const bool isEncrypted = (level & 0x02) != 0 && !content.empty();
        if (protocol_ == 3)
        {
            checkMac(apdu);
            for (size_t i = 16; i-- > 0 && ++counter_[i] == 0;)
                ;
            if (isEncrypted)
                content =
                    unpad(AESHelper::AESDecrypt(content, session_[0], iv(counter_)));
        }
        else
        {
            if (isEncrypted)
            {
                content = DESHelper::DESDecrypt(content, session_[0], ByteVector(8));
                // The length is before the data, with a padding only if it is needed.
                const size_t size = content[0];
                if (protocol_ == 1)
                    EXPECT_EQ((size + 8) / 8 * 8, content.size());
                content = protocol_ == 1 ? sub(content, 1, size) : unpad(content);
            }
            checkMac(join({header, lengthOf(content.size() + 8), content,
                           sub(apdu, apdu.size() - 8)}));
        }
        auto command = join({header, content});
        command[0] &= 0xFB;
        lastCommand_ = join({sub(command, 0, 4), lengthOf(content.size()), content});
        return command;
    }

    ByteVector iv(const ByteVector &counter) const
    {
        return AESHelper::AESEncrypt(counter, session_[0], ByteVector(16));
    }

    ByteVector wrap(ByteVector answer, unsigned short status)
    {
        if (!(level & 0x10))
            return answer;
        const ByteVector sw = {static_cast<unsigned char>(status >> 8),
                               static_cast<unsigned char>(status)};
        if (protocol_ == 2)
        {
            const auto length = static_cast<unsigned char>(answer.size());
            answerMac_        = retailMac(join({lastCommand_, {length}, answer, sw}),
                                          session_[2], answerMac_);
            return join({answer, answerMac_});
        }
        if (status != 0x9000 && sw[0] != 0x62 && sw[0] != 0x63)
            return answer;
        if ((level & 0x20) && !answer.empty())
        {
            auto counter = counter_;
            counter[0]   = 0x80;
            answer = AESHelper::AESEncrypt(pad(answer, 16), session_[0], iv(counter));
        }
        return join(
            {answer, sub(cmac(join({mac_, answer, sw}), session_[2]), 0, macSize_)});
    }

    std::vector<ByteVector> session_;
    ByteVector expected_;
    ByteVector mac_;
    ByteVector answerMac_;
    ByteVector counter_;
    ByteVector lastCommand_;
    ByteVector pending_;
    ByteVector parts_;
    ByteVector loadedHash_;
    ByteVector loadDomain_;

  public:
    bool wrongConfirmation = false;
};

/// Counts the locks that are still held.
template <typename Base>
class LockedCommands : public Base
{
  public:
    int locks    = 0;
    int allLocks = 0;

  protected:
    std::shared_ptr<void> lockCard() const override
    {
        auto self = const_cast<LockedCommands *>(this);
        ++self->locks;
        ++self->allLocks;
        return std::shared_ptr<void>(self, [self](void *) { --self->locks; });
    }
};

struct Fixture
{
    explicit Fixture(int protocol = 3, unsigned char option = 0x70,
                     const ByteVector &key = hex(TEST_KEY))
        : card(std::make_shared<Card>(protocol, option, key))
        , commands(std::make_shared<LockedCommands<JCOPISO7816Commands>>())
        , chip(std::make_shared<JCOPChip>())
    {
        commands->setReaderCardAdapter(card);
        commands->setChip(chip);
        chip->setCommands(commands);
    }

    std::shared_ptr<Card> card;
    std::shared_ptr<LockedCommands<JCOPISO7816Commands>> commands;
    std::shared_ptr<JCOPChip> chip;
};

GlobalPlatformKeySet makeKeys(GlobalPlatformKeyType type, const ByteVector &value)
{
    GlobalPlatformKeySet keys;
    keys.enc = std::make_shared<GlobalPlatformKey>(type, value);
    keys.mac = std::make_shared<GlobalPlatformKey>(type, value);
    keys.dek = std::make_shared<GlobalPlatformKey>(type, value);
    return keys;
}

const auto AES_KEYS = [] { return GlobalPlatformKeySet::getTestKeys(GP_KEY_AES128); };
const auto DES_KEYS = [] { return GlobalPlatformKeySet::getTestKeys(GP_KEY_3DES); };

unsigned char getOption(int protocol)
{
    return protocol == 1 ? 0x05 : protocol == 2 ? 0x55 : 0x70;
}

/// Does the computations but doesn't give the key, as a HSM.
class HiddenStorage : public KeyStorage
{
  public:
    explicit HiddenStorage(const ByteVector &secret)
        : secret_(secret)
    {
    }

    KeyStorageType getType() const override
    {
        return KST_READER_MEMORY;
    }
    std::string getDefaultXmlNodeName() const override
    {
        return "HiddenStorage";
    }
    bool supportsAES() const override
    {
        return true;
    }
    bool supportsTripleDES() const override
    {
        return true;
    }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key>) override
    {
        return AESHelper::AESEncrypt(data, secret_, iv);
    }
    ByteVector tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                std::shared_ptr<Key>) override
    {
        return DESHelper::DESEncrypt(data, secret_, iv);
    }

  private:
    ByteVector secret_;
};

uint32_t crc32(const ByteVector &data)
{
    uint32_t crc = 0xFFFFFFFF;
    for (const auto byte : data)
    {
        crc ^= byte;
        for (int i = 0; i < 8; ++i)
            crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return ~crc;
}

ByteVector little(uint32_t value, int size)
{
    ByteVector result;
    for (int i = 0; i < size; ++i)
        result.push_back(static_cast<unsigned char>(value >> 8 * i));
    return result;
}

using Files = std::vector<std::pair<std::string, ByteVector>>;

ByteVector makeZip(const Files &files, bool isDeflated = false)
{
    ByteVector content, directory;
    for (const auto &file : files)
    {
        const ByteVector name(file.first.begin(), file.first.end());
        const auto &data = file.second;
        const auto size  = static_cast<uint32_t>(data.size());
        // A deflated file can be made of a block that is not compressed.
        const auto stored =
            isDeflated ? join({{0x01}, little(size, 2), little(~size, 2), data}) : data;
        const auto common =
            join({little(0, 2), little(isDeflated ? 8 : 0, 2), little(0, 4),
                  little(crc32(data), 4), little(static_cast<uint32_t>(stored.size()), 4),
                  little(size, 4), little(static_cast<uint32_t>(name.size()), 2),
                  little(0, 2)});
        directory = join({directory, hex("504B010214001400"), common, little(0, 10),
                          little(static_cast<uint32_t>(content.size()), 4), name});
        content   = join({content, hex("504B03041400"), common, name, stored});
    }
    const auto count = little(static_cast<uint32_t>(files.size()), 2);
    return join({content, directory, hex("504B050600000000"), count, count,
                 little(static_cast<uint32_t>(directory.size()), 4),
                 little(static_cast<uint32_t>(content.size()), 4), little(0, 2)});
}

ByteVector component(unsigned char tag, const ByteVector &data)
{
    return join({{tag, static_cast<unsigned char>(data.size() >> 8),
                  static_cast<unsigned char>(data.size())},
                 data});
}

Files makeCapFiles(const std::vector<ByteVector> &applets = {APPLET})
{
    ByteVector list = {static_cast<unsigned char>(applets.size())};
    for (const auto &aid : applets)
        list = join({list, {static_cast<unsigned char>(aid.size())}, aid, {0x00, 0x08}});
    // Not in the order of the specification.
    const std::string folder = "test/javacard/";
    return {{"META-INF/MANIFEST.MF", {0x41}},
            {folder + "Header.cap",
             component(1, join({hex("DECAFFED0102040201"), {0x05}, PACKAGE}))},
            {folder + "Directory.cap", component(2, ByteVector(20, 0x02))},
            {folder + "Applet.cap", component(3, list)},
            {folder + "Import.cap", component(4, ByteVector(10, 0x04))},
            {folder + "ConstantPool.cap", component(5, ByteVector(30, 0x05))},
            {folder + "Class.cap", component(6, ByteVector(12, 0x06))},
            {folder + "Method.cap", component(7, ByteVector(600, 0x07))},
            {folder + "StaticField.cap", component(8, ByteVector(10, 0x08))},
            {folder + "RefLocation.cap", component(9, ByteVector(9, 0x09))},
            {folder + "Descriptor.cap", component(11, ByteVector(9, 0x0B))}};
}

const ByteVector INSTALL_PARAMETERS = {0x01, 0x02, 0x03};
}

TEST(test_globalplatform, KnownVectorsOfTheStorages)
{
    const auto storage = std::make_shared<ComputerMemoryKeyStorage>();
    // NIST SP 800-38A, F.2.3
    auto key = std::make_shared<GlobalPlatformKey>(
        GP_KEY_AES192, hex("8E73B0F7DA0E6452C810F32B809079E562F8EAD2522C6B7B"));
    const auto iv    = hex("000102030405060708090A0B0C0D0E0F");
    const auto plain = hex("6BC1BEE22E409F96E93D7E117393172A");
    EXPECT_EQ(hex("4F021DB243BC633D7178183A9FA071E8"),
              storage->aesEncrypt(plain, iv, key));

    // NIST SP 800-67, B.1
    key = std::make_shared<GlobalPlatformKey>(
        GP_KEY_AES192, hex("0123456789ABCDEF23456789ABCDEF01456789ABCDEF0123"));
    const auto text = hex("5468652071756663");
    EXPECT_TRUE(storage->supportsTripleDES());
    const auto encrypted = storage->tripleDESEncrypt(text, ByteVector(8), key);
    EXPECT_EQ(hex("A826FD8CE53B855F"), encrypted);
    EXPECT_EQ(text, storage->tripleDESDecrypt(encrypted, ByteVector(8), key));
    EXPECT_THROW(storage->tripleDESEncrypt(ByteVector(7), ByteVector(8), key),
                 LibLogicalAccessException);

    const std::vector<std::shared_ptr<KeyStorage>> others = {
        std::make_shared<ReaderMemoryKeyStorage>(), std::make_shared<TPMKeyStorage>()};
    for (const auto &other : others)
    {
        EXPECT_FALSE(other->supportsTripleDES());
        EXPECT_THROW(other->tripleDESEncrypt(text, ByteVector(8), key),
                     LibLogicalAccessException);
    }
}

TEST(test_globalplatform, KeysAreSaved)
{
    boost::property_tree::ptree tree;
    GlobalPlatformKey key(GP_KEY_AES256, ByteVector(32, 0x12));
    key.serialize(tree);
    GlobalPlatformKey copy;
    copy.unSerialize(tree.get_child("GlobalPlatformKey"));
    EXPECT_EQ(GP_KEY_AES256, copy.getKeyType());
    EXPECT_EQ(key.getData(), copy.getData());

    EXPECT_THROW(GlobalPlatformKey(GP_KEY_AES128, ByteVector(24)),
                 LibLogicalAccessException);
    EXPECT_THROW(GlobalPlatformKeySet::getTestKeys(GP_KEY_AES256),
                 LibLogicalAccessException);
}

TEST(test_globalplatform, SecureChannels)
{
    struct Variant
    {
        int protocol;
        unsigned char option;
        size_t keySize;
        unsigned char level;
    };
    const Variant variants[] = {
        {1, 0x05, 16, 0x03}, {1, 0x15, 16, 0x03}, {3, 0x01, 16, 0x03},
        {3, 0x31, 24, 0x13}, {3, 0x71, 16, 0x33}, {3, 0x61, 32, 0x33},
        {2, 0x55, 16, 0x03}, {2, 0x15, 16, 0x03}, {2, 0x45, 16, 0x03},
        {2, 0x75, 16, 0x13}, {3, 0x00, 16, 0x03}, {3, 0x10, 16, 0x03},
        {3, 0x20, 16, 0x13}, {3, 0x60, 24, 0x33}, {3, 0x70, 32, 0x33}};
    for (const auto &variant : variants)
        for (const bool isEncrypted : {true, false})
        {
            SCOPED_TRACE(std::to_string(variant.protocol) + " " +
                         std::to_string(variant.option));
            const ByteVector value(variant.keySize, 0x5C);
            Fixture f(variant.protocol, variant.option, value);
            f.card->useGetResponse = variant.keySize == 32;
            const auto oid         = encodeTLV(
                0x06,
                join({hex("2A864886FC6B04"),
                      {static_cast<unsigned char>(variant.protocol), variant.option}}));
            f.card->data[0x66] = encodeTLV(0x66, encodeTLV(0x73, encodeTLV(0x64, oid)));
            f.card->applets    = {APPLET, OTHER_APPLET};
            const auto type    = variant.protocol != 3   ? GP_KEY_3DES
                                 : variant.keySize == 16 ? GP_KEY_AES128
                                 : variant.keySize == 24 ? GP_KEY_AES192
                                                         : GP_KEY_AES256;
            GlobalPlatformChannelOptions options;
            options.encryptCommands = isEncrypted;
            f.commands->selectSecurityDomain();
            f.commands->openSecureChannel(makeKeys(type, value), options);
            EXPECT_EQ(isEncrypted ? variant.level : variant.level & 0x11, f.card->level);

            const auto applets = f.commands->getApplets();
            ASSERT_EQ(2U, applets.size());
            EXPECT_EQ(OTHER_APPLET, applets[1].aid);
            f.commands->setLocked(APPLET, true);
            EXPECT_TRUE(f.commands->getApplets()[0].isLocked());
            const auto domain = f.commands->getMainSecurityDomain();
            EXPECT_EQ(MAIN_DOMAIN, domain.aid);
            EXPECT_TRUE(domain.isSecurityDomain());

            // The largest block, after ones with each possible padding.
            const bool isLong = variant.protocol == 3 && (variant.option & 0x01);
            const ByteVector block(
                (isEncrypted ? 239 : 247) - (isLong ? isEncrypted ? 16 : 8 : 0), 0x33);
            for (size_t size = 1; size <= 17; ++size)
            {
                f.card->storedData.clear();
                f.commands->personalize({}, {ByteVector(size, 0x80)});
                EXPECT_EQ(ByteVector(size, 0x80), f.card->storedData);
            }
            f.card->storedData.clear();
            f.commands->personalize({}, {block});
            EXPECT_EQ(block, f.card->storedData);
            // This error is found before anything is sent.
            const int received = f.card->received;
            EXPECT_THROW(f.commands->personalize({}, {join({block, {0}})}),
                         LibLogicalAccessException);
            EXPECT_EQ(received, f.card->received);
            EXPECT_TRUE(f.commands->isSecureChannelOpen());
            EXPECT_EQ(1, f.commands->locks);
            f.commands->closeSecureChannel();
            EXPECT_EQ(0, f.commands->locks);
        }
}

TEST(test_globalplatform, WrongKeysAreNotSentToTheCard)
{
    for (const int protocol : {1, 2, 3})
    {
        const bool isDES = protocol != 3;
        Fixture f(protocol, getOption(protocol), ByteVector(16, 0x11));
        EXPECT_THROW(f.commands->openSecureChannel(isDES ? DES_KEYS() : AES_KEYS()),
                     LibLogicalAccessException);
        const auto &sent = f.card->instructions;
        EXPECT_EQ(1, std::count(sent.begin(), sent.end(), 0x50)) << "No other attempt";
        EXPECT_EQ(0, std::count(sent.begin(), sent.end(), 0x82));
        EXPECT_FALSE(f.commands->isSecureChannelOpen());
        EXPECT_EQ(1, f.commands->allLocks);
        EXPECT_EQ(0, f.commands->locks);

        // Keys of the other protocol
        EXPECT_THROW(f.commands->openSecureChannel(isDES ? AES_KEYS() : DES_KEYS()),
                     LibLogicalAccessException);
        EXPECT_EQ(0, std::count(sent.begin(), sent.end(), 0x82));
    }
}

TEST(test_globalplatform, UnsupportedChannelsAreRefused)
{
    {
        Fixture f(1, 0x04);
        f.card->data[0x66] = encodeTLV(
            0x66, encodeTLV(0x73, encodeTLV(0x64, hex("06092A864886FC6B040104"))));
        EXPECT_THROW(f.commands->openSecureChannel(DES_KEYS()),
                     LibLogicalAccessException);
        const auto &sent = f.card->instructions;
        EXPECT_EQ(0, std::count(sent.begin(), sent.end(), 0x82));
        EXPECT_EQ(0, f.commands->locks);
    }
    Fixture f;
    auto keys    = AES_KEYS();
    keys.version = 0x44;
    EXPECT_THROW(f.commands->openSecureChannel(keys), CardException);
    f.card->errors[0x82] = 0x6982;
    EXPECT_THROW(f.commands->openSecureChannel(AES_KEYS()), CardException);
    EXPECT_THROW(f.commands->getApplets(), LibLogicalAccessException);
}

TEST(test_globalplatform, LongMacsAreFoundWithoutCardData)
{
    Fixture f(3, 0x71);
    f.commands->openSecureChannel(AES_KEYS());
    EXPECT_TRUE(f.commands->getApplets().empty());
    const auto &sent = f.card->instructions;
    EXPECT_EQ(2, std::count(sent.begin(), sent.end(), 0x50));
    EXPECT_EQ(1, std::count(sent.begin(), sent.end(), 0x82));

    // The card doesn't do what it says.
    for (const bool isLong : {false, true})
    {
        Fixture other(3, isLong ? 0x71 : 0x70);
        other.card->optionInAnswer = isLong ? 0x70 : 0x71;
        EXPECT_THROW(other.commands->openSecureChannel(AES_KEYS()),
                     LibLogicalAccessException);
        const auto &instructions = other.card->instructions;
        EXPECT_EQ(0, std::count(instructions.begin(), instructions.end(), 0x82));
    }

    // 3DES keys never need a long challenge.
    Fixture des(2, 0x55);
    des.card->errors[0x50] = 0x6700;
    EXPECT_THROW(des.commands->openSecureChannel(DES_KEYS()), CardException);
    EXPECT_EQ(1, std::count(des.card->instructions.begin(), des.card->instructions.end(),
                            0x50));
}

TEST(test_globalplatform, ErrorsOfTheChannelCloseIt)
{
    for (const int error : {0, 1, 2, 3})
    {
        Fixture f;
        f.card->applets = {APPLET};
        f.commands->openSecureChannel(AES_KEYS());
        f.card->disconnected  = error == 0;
        f.card->damageAnswers = error == 1;
        if (error >= 2)
            f.card->errors[0xF2] = error == 2 ? 0x6982 : 0x6985;
        EXPECT_THROW(f.commands->getApplets(), LibLogicalAccessException);
        // The last one is a simple refusal.
        EXPECT_EQ(error == 3, f.commands->isSecureChannelOpen());
        EXPECT_EQ(error == 3 ? 1 : 0, f.commands->locks);
    }
}

TEST(test_globalplatform, KeysStayInTheirStorage)
{
    for (const int protocol : {1, 2, 3})
    {
        Fixture f(protocol, getOption(protocol));
        const auto type = protocol != 3 ? GP_KEY_3DES : GP_KEY_AES128;
        const auto key  = std::make_shared<GlobalPlatformKey>(type);
        key->setKeyStorage(std::make_shared<HiddenStorage>(hex(TEST_KEY)));
        GlobalPlatformKeySet keys;
        keys.enc = keys.mac = keys.dek = key;
        f.commands->openSecureChannel(keys);
        EXPECT_TRUE(f.commands->getApplets().empty());

        // These ones can't be written in a card, as their storage doesn't give them.
        keys.version = 1;
        EXPECT_THROW(f.commands->putKeys(keys, 0), LibLogicalAccessException);
        const auto &sent = f.card->instructions;
        EXPECT_EQ(0, std::count(sent.begin(), sent.end(), 0xD8));
        auto newKeys    = makeKeys(type, ByteVector(16, 0x77));
        newKeys.version = 1;
        f.commands->putKeys(newKeys, 0);
        EXPECT_EQ(ByteVector(16, 0x77), f.card->keys[2]);
    }
}

TEST(test_globalplatform, DiversifiedKeys)
{
    using Diversification = GlobalPlatformKeyDiversification;
    for (const auto method :
         {Diversification::EMV, Diversification::VISA2, Diversification::KDF3})
    {
        const bool isAES  = method == Diversification::KDF3;
        const auto type   = isAES ? GP_KEY_AES128 : GP_KEY_3DES;
        const auto master = std::make_shared<GlobalPlatformKey>(type);
        master->setKeyStorage(std::make_shared<HiddenStorage>(hex(TEST_KEY)));
        master->setKeyDiversification(std::make_shared<Diversification>(method));

        Fixture f(isAES ? 3 : 2, isAES ? 0x70 : 0x55);
        for (unsigned char i = 0; i < 3; ++i)
        {
            const unsigned char id = i + 1;
            if (isAES)
                f.card->keys[i] = openssl::CMACCrypto::cmac(
                    hex(TEST_KEY), "aes", join({{1, 0, 0, 0, id, 0}, CARD_DATA}), {});
            else
            {
                const auto part = method == Diversification::EMV ? hex("040506070809")
                                                                 : hex("000104050607");
                f.card->keys[i].clear();
                for (const unsigned char c : {0xF0, 0x0F})
                    f.card->keys[i] =
                        join({f.card->keys[i],
                              DESHelper::DESEncrypt(join({part, {c, id}}), hex(TEST_KEY),
                                                    ByteVector(8))});
            }
        }
        const auto masterData = master->getData();
        GlobalPlatformKeySet keys;
        keys.enc = keys.mac = keys.dek = master;
        f.commands->openSecureChannel(keys);
        EXPECT_TRUE(f.commands->isSecureChannelOpen());
        EXPECT_EQ(masterData, master->getData())
            << "The key of the application is changed";

        boost::property_tree::ptree tree;
        Diversification(method).serialize(tree);
        Diversification copy;
        copy.unSerialize(tree.get_child("GlobalPlatformKeyDiversification"));
        EXPECT_EQ(method, copy.getMethod());
    }
    auto key = std::make_shared<GlobalPlatformKey>(GP_KEY_AES128, hex(TEST_KEY));
    EXPECT_THROW(Diversification().getDiversifiedKey(key, ByteVector(11)),
                 LibLogicalAccessException);
}

TEST(test_globalplatform, PutKeys)
{
    // Also from 3DES to AES, and with keys that are not whole blocks.
    const struct
    {
        int protocol;
        GlobalPlatformKeyType type;
        size_t size;
    } variants[] = {{1, GP_KEY_3DES, 16},   {1, GP_KEY_AES192, 24},
                    {2, GP_KEY_3DES, 16},   {2, GP_KEY_AES128, 16},
                    {3, GP_KEY_AES128, 16}, {3, GP_KEY_AES192, 24},
                    {3, GP_KEY_AES256, 32}};
    for (const auto &variant : variants)
    {
        Fixture f(variant.protocol, getOption(variant.protocol));
        f.commands->openSecureChannel(variant.protocol != 3 ? DES_KEYS() : AES_KEYS());
        GlobalPlatformKeySet keys;
        keys.enc = std::make_shared<GlobalPlatformKey>(variant.type,
                                                       ByteVector(variant.size, 0x21));
        keys.mac = std::make_shared<GlobalPlatformKey>(variant.type,
                                                       ByteVector(variant.size, 0x43));
        keys.dek = std::make_shared<GlobalPlatformKey>(variant.type,
                                                       ByteVector(variant.size, 0x65));
        keys.version = 0x30;
        f.commands->putKeys(keys, 0x20);
        const auto &command = f.card->commands.back();
        EXPECT_EQ(hex("80D8208130"), sub(command, 0, 5));
        EXPECT_EQ(0x30, f.card->keyVersion);
        EXPECT_EQ(ByteVector(variant.size, 0x21), f.card->keys[0]);
        EXPECT_EQ(ByteVector(variant.size, 0x43), f.card->keys[1]);
        EXPECT_EQ(ByteVector(variant.size, 0x65), f.card->keys[2]);
    }

    Fixture f;
    f.commands->openSecureChannel(AES_KEYS());
    auto keys = AES_KEYS();
    for (const unsigned char version : {0x00, 0x80, 0xFF})
    {
        keys.version = version;
        EXPECT_THROW(f.commands->putKeys(keys, 0), LibLogicalAccessException);
    }
    keys.version = 1;
    keys.dek     = std::make_shared<GlobalPlatformKey>(GP_KEY_AES256, ByteVector(32));
    EXPECT_THROW(f.commands->putKeys(keys, 0), LibLogicalAccessException);
    EXPECT_TRUE(f.card->commands.empty());
    keys.dek                  = keys.enc;
    f.card->wrongConfirmation = true;
    EXPECT_THROW(f.commands->putKeys(keys, 0), CardException);
}

TEST(test_globalplatform, DelegatedManagement)
{
    const CapFile package(makeZip(makeCapFiles()));
    const ByteVector privateKey(32, 0x31);
    const ByteVector aesKey(16, 0x32);
    const ByteVector otherDomain = hex("F0AABBCCDD");
    for (const int protocol : {1, 2, 3})
        for (const bool isP256 : {true, false})
        {
            SCOPED_TRACE(std::to_string(protocol) + (isP256 ? " P-256" : " AES"));
            Fixture f(protocol, getOption(protocol));
            std::shared_ptr<Key> key;
            if (isP256)
                key = std::make_shared<P256Key>(privateKey);
            else
                key = std::make_shared<GlobalPlatformKey>(GP_KEY_AES128, aesKey);
            const GlobalPlatformTokenSigner signer(key);
            const auto publicKey = p256::getPublicKey(privateKey);
            f.card->needsToken   = true;
            f.card->tokenKey     = isP256 ? publicKey : aesKey;
            f.card->receiptKey   = isP256 ? privateKey : aesKey;
            unsigned short count = 0;
            const auto check     = [&](const GlobalPlatformReceipt &receipt)
            {
                EXPECT_TRUE(receipt.isPresent());
                EXPECT_EQ(++count, receipt.counter);
                EXPECT_EQ(hex("C1C2C3C4"), receipt.cardData);
                const auto receiptKey =
                    std::make_shared<GlobalPlatformKey>(GP_KEY_AES128, aesKey);
                EXPECT_EQ(isP256, receipt.verify(publicKey));
                EXPECT_EQ(!isP256, receipt.verify(receiptKey));
                auto changed = receipt;
                changed.signedData.back() ^= 1;
                EXPECT_FALSE(changed.verify(publicKey));
                EXPECT_FALSE(changed.verify(receiptKey));
            };

            f.commands->selectSecurityDomain();
            f.commands->openSecureChannel(protocol != 3 ? DES_KEYS() : AES_KEYS());
            EXPECT_THROW(f.commands->loadPackage(package), CardException);
            EXPECT_THROW(f.commands->remove(APPLET), CardException);

            for (const auto hash : {GlobalPlatformHash::SHA1, GlobalPlatformHash::SHA256})
            {
                GlobalPlatformLoadOptions load;
                load.hash        = hash;
                load.token.value = signer.signLoad(package, load);
                EXPECT_EQ(isP256 ? 64U : 16U, load.token.value.size());
                check(f.commands->loadPackage(package, load));

                // For another security domain, with all that limits the token
                load.securityDomain                   = otherDomain;
                load.token.issuerIdentificationNumber = hex("112233");
                load.token.cardImageNumber            = hex("44556677");
                load.token.providerIdentifier         = hex("88");
                load.token.number                     = hex("01");
                EXPECT_THROW(f.commands->loadPackage(package, load), CardException);
                load.token.value = signer.signLoad(package, load);
                check(f.commands->loadPackage(package, load));
            }

            GlobalPlatformInstallOptions install;
            install.parameters   = INSTALL_PARAMETERS;
            install.instance     = OTHER_APPLET;
            install.token.number = hex("02");
            install.token.value  = signer.signInstallation(PACKAGE, APPLET, install);
            check(f.commands->installApplet(PACKAGE, APPLET, install));
            EXPECT_EQ(OTHER_APPLET, f.card->applets.back());

            GlobalPlatformToken token;
            token.number = hex("03");
            token.value  = signer.signChangeOfDomain(OTHER_APPLET, otherDomain, token);
            check(f.commands->changeSecurityDomain(OTHER_APPLET, otherDomain, token));
            EXPECT_THROW(f.commands->changeSecurityDomain(APPLET, otherDomain, token),
                         CardException);

            token.value = signer.signRemoval(PACKAGE, true, token);
            check(f.commands->remove(PACKAGE, true, token));
            EXPECT_THROW(f.commands->remove(PACKAGE, false, token), CardException);
            token.number = hex("04");
            EXPECT_THROW(f.commands->remove(PACKAGE, true, token), CardException);
            EXPECT_TRUE(f.commands->isSecureChannelOpen());
        }
}

TEST(test_globalplatform, TokensAreForOneOperation)
{
    Fixture f;
    const auto key = std::make_shared<P256Key>(ByteVector(32, 0x31));
    const GlobalPlatformTokenSigner signer(key);
    f.card->needsToken = true;
    f.card->tokenKey   = p256::getPublicKey(key->getData());
    f.commands->openSecureChannel(AES_KEYS());

    // Another package with the same AID
    const CapFile package(makeZip(makeCapFiles()));
    auto files             = makeCapFiles();
    files[7].second.back() = 0x55;
    const CapFile otherPackage(makeZip(files));
    ASSERT_EQ(package.getAID(), otherPackage.getAID());
    GlobalPlatformLoadOptions load;
    load.token.value = signer.signLoad(package, load);
    EXPECT_THROW(f.commands->loadPackage(otherPackage, load), CardException);
    EXPECT_FALSE(f.commands->loadPackage(package, load).isPresent()) << "No receipt key";

    GlobalPlatformInstallOptions install;
    install.token.value = signer.signInstallation(PACKAGE, APPLET, install);
    auto changed        = install;
    changed.privileges  = GP_PRIVILEGE_CARD_LOCK;
    EXPECT_THROW(f.commands->installApplet(PACKAGE, APPLET, changed), CardException);
    changed          = install;
    changed.instance = OTHER_APPLET;
    EXPECT_THROW(f.commands->installApplet(PACKAGE, APPLET, changed), CardException);
    changed            = install;
    changed.parameters = {0x01};
    EXPECT_THROW(f.commands->installApplet(PACKAGE, APPLET, changed), CardException);
    EXPECT_THROW(f.commands->installApplet(PACKAGE, OTHER_APPLET, install),
                 CardException);
    EXPECT_TRUE(f.card->applets.empty());
    f.commands->installApplet(PACKAGE, APPLET, install);

    // The whole command, with an AES key. The token is the CMAC of a known message.
    const ByteVector aesKey(16, 0x32);
    const GlobalPlatformTokenSigner aesSigner(
        std::make_shared<GlobalPlatformKey>(GP_KEY_AES128, aesKey));
    f.card->tokenKey = aesKey;
    GlobalPlatformToken token;
    token.number        = {0x07};
    token.value         = aesSigner.signRemoval(APPLET, false, token);
    const auto expected = join({hex("4F06"), APPLET, hex("B603930107")});
    EXPECT_EQ(
        openssl::CMACCrypto::cmac(aesKey, "aes", join({hex("00000D"), expected}), {}),
        token.value);
    f.commands->remove(APPLET, false, token);
    EXPECT_EQ(join({hex("80E40000"), expected, hex("9E10"), token.value}),
              f.card->commands.back());

    EXPECT_THROW(GlobalPlatformTokenSigner(nullptr), LibLogicalAccessException);
    EXPECT_THROW(
        GlobalPlatformTokenSigner(std::make_shared<GlobalPlatformKey>(GP_KEY_3DES)),
        LibLogicalAccessException);
}

TEST(test_globalplatform, MalformedReceipts)
{
    const auto key = std::make_shared<GlobalPlatformKey>(GP_KEY_AES128, ByteVector(16));
    // The operation is done: this must not look like a failure.
    for (const auto answer :
         {"", "00", "01", "0100", "0201AA", "0401AA0100", "0501AA020001",
          "0601AA02000102", "82000101", "81", "0501AA03000102"})
    {
        const auto receipt = globalplatform::readReceipt(hex(answer), {APPLET});
        EXPECT_FALSE(receipt.isPresent()) << answer;
        EXPECT_FALSE(receipt.verify(key));
    }
    const auto receipt =
        globalplatform::readReceipt(hex("0A02AABB02010201CC0155"), {PACKAGE, APPLET});
    EXPECT_EQ(hex("AABB"), receipt.signature);
    EXPECT_EQ(0x0102, receipt.counter);
    EXPECT_EQ(hex("CC"), receipt.cardData);
    // With the number of the token
    EXPECT_EQ(join({hex("02010201CC0155"), {5}, PACKAGE, {6}, APPLET}),
              receipt.signedData);
    EXPECT_FALSE(receipt.verify(key));
    EXPECT_THROW(receipt.verify(ByteVector(65)), LibLogicalAccessException);
    EXPECT_THROW(receipt.verify(std::make_shared<GlobalPlatformKey>(GP_KEY_3DES)),
                 LibLogicalAccessException);
}

TEST(test_globalplatform, LongCommandsAreSplit)
{
    const ByteVector tokenKey(16, 0x31);
    const GlobalPlatformTokenSigner signer(
        std::make_shared<GlobalPlatformKey>(GP_KEY_AES128, tokenKey));
    const std::pair<int, unsigned char> variants[] = {{2, 0x55}, {2, 0x75}, {3, 0x00},
                                                      {3, 0x60}, {3, 0x70}, {3, 0x71}};
    for (const auto &variant : variants)
        for (const bool isEncrypted : {true, false})
        {
            SCOPED_TRACE(std::to_string(variant.first) + " " +
                         std::to_string(variant.second));
            Fixture f(variant.first, variant.second);
            f.card->needsToken = true;
            f.card->tokenKey   = tokenKey;
            GlobalPlatformChannelOptions options;
            options.encryptCommands = isEncrypted;
            f.commands->openSecureChannel(variant.first == 2 ? DES_KEYS() : AES_KEYS(),
                                          options);
            // All the sizes around the limits, then large ones
            std::vector<size_t> sizes = {500, 1000, 5000};
            for (size_t size = 150; size < 270; ++size)
                sizes.push_back(size);
            for (const auto size : sizes)
            {
                GlobalPlatformInstallOptions install;
                install.parameters.assign(size, 0x5A);
                install.token.value = signer.signInstallation(PACKAGE, APPLET, install);
                f.commands->installApplet(PACKAGE, APPLET, install);
            }
            EXPECT_EQ(sizes.size(), f.card->applets.size());
            EXPECT_TRUE(f.commands->getMainSecurityDomain().isSecurityDomain());

            f.card->refuseParts = true;
            GlobalPlatformInstallOptions install;
            install.parameters.assign(500, 0x5A);
            EXPECT_THROW(f.commands->installApplet(PACKAGE, APPLET, install),
                         CardException);
            EXPECT_FALSE(f.commands->isSecureChannelOpen());
            EXPECT_EQ(0, f.commands->locks);
        }

    // SCP01 can't have more than 255 bytes. Nothing is sent.
    Fixture f(1, 0x05);
    f.commands->openSecureChannel(DES_KEYS());
    const int received = f.card->received;
    GlobalPlatformInstallOptions install;
    install.parameters.assign(500, 0x5A);
    EXPECT_THROW(f.commands->installApplet(PACKAGE, APPLET, install),
                 LibLogicalAccessException);
    EXPECT_EQ(received, f.card->received);
    install.parameters.resize(225);
    f.commands->installApplet(PACKAGE, APPLET, install);
    EXPECT_EQ(253U, f.card->commands.back().size() - 4);
}

TEST(test_globalplatform, SecurityDomainOfAnotherCompany)
{
    for (const int protocol : {1, 2, 3})
    {
        Fixture f(protocol, getOption(protocol));
        f.commands->openSecureChannel(protocol != 3 ? DES_KEYS() : AES_KEYS());
        GlobalPlatformInstallOptions options;
        options.privileges = GP_PRIVILEGE_DELEGATED_MANAGEMENT;
        f.commands->createSecurityDomain(APPLET, options);
        EXPECT_EQ(join({hex("80E60C00"),
                        hex("07A0000001515350"),
                        hex("08A000000151535041"),
                        {6},
                        APPLET,
                        hex("01A002C90000")}),
                  f.card->commands.back());
        f.commands->createSecurityDomain(APPLET);
        EXPECT_EQ(hex("018002C90000"),
                  sub(f.card->commands.back(), f.card->commands.back().size() - 6));
        EXPECT_THROW(f.commands->createSecurityDomain({}), LibLogicalAccessException);
        f.commands->changeSecurityDomain(APPLET, APPLET);
        EXPECT_EQ(join({hex("80E6100006"), APPLET, hex("0006"), APPLET, hex("000000")}),
                  f.card->commands.back());

        // Only the public key is needed.
        const auto publicKey = p256::getPublicKey(ByteVector(32, 0x31));
        const auto key       = std::make_shared<P256Key>();
        key->setPublicKey(publicKey);
        f.commands->putTokenKey(key);
        EXPECT_EQ(hex("80D8000170B041"), sub(f.card->commands.back(), 0, 7));
        EXPECT_EQ(publicKey, f.card->tokenKey);
        f.commands->putTokenKey(key, true);
        EXPECT_EQ(hex("80D8700170"), sub(f.card->commands.back(), 0, 5));

        const auto aesKey =
            std::make_shared<GlobalPlatformKey>(GP_KEY_AES192, ByteVector(24, 0x44));
        f.commands->putTokenKey(aesKey);
        EXPECT_EQ(ByteVector(24, 0x44), f.card->tokenKey);
        f.commands->putReceiptKey(aesKey);
        EXPECT_EQ(ByteVector(24, 0x44), f.card->receiptKey);
        EXPECT_EQ(hex("80D8000171"), sub(f.card->commands.back(), 0, 5));

        const auto desKey = std::make_shared<GlobalPlatformKey>(GP_KEY_3DES);
        EXPECT_THROW(f.commands->putTokenKey(desKey), LibLogicalAccessException);
        EXPECT_THROW(f.commands->putTokenKey(nullptr), LibLogicalAccessException);
        EXPECT_THROW(f.commands->putReceiptKey(desKey), LibLogicalAccessException);
        EXPECT_THROW(f.commands->putReceiptKey(nullptr), LibLogicalAccessException);
        EXPECT_TRUE(f.commands->isSecureChannelOpen());
    }
}

TEST(test_globalplatform, CapFileIsRead)
{
    for (const bool isDeflated : {false, true})
    {
        const CapFile cap(makeZip(makeCapFiles({APPLET, OTHER_APPLET}), isDeflated));
        EXPECT_EQ(PACKAGE, cap.getAID());
        EXPECT_EQ("1.2", cap.getVersion());
        EXPECT_EQ((std::vector<ByteVector>{APPLET, OTHER_APPLET}), cap.getApplets());
        // The order of the specification, without the description.
        ByteVector tags;
        const auto &data = cap.getLoadData();
        for (size_t i = 0; i < data.size(); i += 3 + (data[i + 1] << 8 | data[i + 2]))
            tags.push_back(data[i]);
        EXPECT_EQ(ByteVector({1, 2, 4, 3, 6, 7, 8, 5, 9}), tags);
    }
}

TEST(test_globalplatform, DamagedCapFilesAreRefused)
{
    const auto good = makeZip(makeCapFiles(), true);
    for (size_t size = 0; size < good.size(); ++size)
        EXPECT_THROW(CapFile(sub(good, 0, size)), LibLogicalAccessException) << size;
    // Any change must be found, or have no consequence.
    const auto expected = CapFile(good).getLoadData();
    for (size_t i = 0; i < good.size(); ++i)
    {
        auto damaged = good;
        damaged[i] ^= 0xFF;
        try
        {
            EXPECT_EQ(expected, CapFile(damaged).getLoadData()) << i;
        }
        catch (const LibLogicalAccessException &)
        {
        }
    }

    auto files = makeCapFiles();
    files.erase(files.begin() + 7); // Method
    EXPECT_THROW(CapFile{makeZip(files)}, LibLogicalAccessException);
    files = makeCapFiles();
    files.emplace_back("other/javacard/Header.cap", files[1].second);
    EXPECT_THROW(CapFile{makeZip(files)}, LibLogicalAccessException);
    files                  = makeCapFiles();
    files[3].second.back() = 0;
    files[3].second[4]     = 0x40; // Length of the AID of the applet
    EXPECT_THROW(CapFile{makeZip(files)}, LibLogicalAccessException);
    EXPECT_THROW(CapFile::open("missing.cap"), LibLogicalAccessException);
}

TEST(test_globalplatform, InstallationWithTheService)
{
    Fixture f;
    const auto service = std::dynamic_pointer_cast<AppletManagementCardService>(
        f.chip->getService(CST_APPLET_MANAGEMENT));
    ASSERT_NE(nullptr, service);
    AppletInstallation installation;
    installation.file       = makeZip(makeCapFiles());
    installation.parameters = INSTALL_PARAMETERS;
    EXPECT_THROW(service->install(installation), LibLogicalAccessException) << "No keys";
    EXPECT_EQ(0, f.card->received);

    const auto keys = AES_KEYS();
    service->setKeys(keys.enc, keys.mac, keys.dek);
    service->install(installation);
    EXPECT_EQ(encodeTLV(0xC4, CapFile(installation.file).getLoadData()),
              f.card->loadedPackage);
    EXPECT_EQ((std::vector<ByteVector>{APPLET}), f.card->applets);
    EXPECT_EQ(join({hex("80E6020005"), PACKAGE, hex("00000000")}), f.card->commands[0]);
    EXPECT_EQ(join({hex("80E60C0005"),
                    PACKAGE,
                    {6},
                    APPLET,
                    {6},
                    APPLET,
                    hex("010005C90301020300")}),
              f.card->commands.back());
    EXPECT_EQ(1, f.commands->allLocks);
    EXPECT_EQ(0, f.commands->locks);

    // Again, with its deletion first.
    installation.replace = true;
    f.card->commands.clear();
    service->install(installation);
    const auto deletion = join({hex("80E400804F05"), PACKAGE});
    EXPECT_EQ(1, std::count(f.card->commands.begin(), f.card->commands.end(), deletion));

    EXPECT_EQ(2U, service->getApplets().size());
    service->setLocked(APPLET, true);
    EXPECT_TRUE(service->getApplets()[0].isLocked);
    service->setLocked(APPLET, false);
    EXPECT_FALSE(service->getApplets()[0].isLocked);
    service->personalize(APPLET, {{0x01}, {0x02}});
    EXPECT_EQ(ByteVector({0x01, 0x02}), f.card->storedData);
    EXPECT_EQ(hex("80E2800102"), f.card->commands.back());
    service->remove(APPLET);
    EXPECT_EQ(join({hex("80E400004F06"), APPLET}), f.card->commands.back());
    EXPECT_EQ(0, f.commands->locks);
}

TEST(test_globalplatform, InterruptedInstallation)
{
    Fixture f;
    const auto service = std::dynamic_pointer_cast<AppletManagementCardService>(
        f.chip->getService(CST_APPLET_MANAGEMENT));
    const auto keys = AES_KEYS();
    service->setKeys(keys.enc, keys.mac, keys.dek);
    AppletInstallation installation;

    // Nothing is sent if the file is wrong, or if the applet is not known.
    installation.file = ByteVector(100, 0x50);
    EXPECT_THROW(service->install(installation), LibLogicalAccessException);
    installation.file = makeZip(makeCapFiles({APPLET, OTHER_APPLET}));
    EXPECT_THROW(service->install(installation), LibLogicalAccessException);
    installation.applet = PACKAGE;
    EXPECT_THROW(service->install(installation), LibLogicalAccessException);
    EXPECT_EQ(0, f.card->received);

    installation.applet = OTHER_APPLET;
    for (const unsigned char ins : {0xE6, 0xE8})
    {
        f.card->errors = {{ins, static_cast<unsigned short>(0x6A84)}};
        EXPECT_THROW(service->install(installation), CardException);
        EXPECT_TRUE(f.card->applets.empty());
        EXPECT_FALSE(f.commands->isSecureChannelOpen());
        EXPECT_EQ(0, f.commands->locks);
    }
}

TEST(test_globalplatform, CardInformation)
{
    Fixture f;
    f.commands->selectSecurityDomain();
    auto info = f.commands->getCardInformation();
    EXPECT_EQ(MAIN_DOMAIN, info.securityDomain);
    EXPECT_TRUE(info.version.empty());
    EXPECT_TRUE(info.productionData.empty());

    ByteVector production(42);
    for (size_t i = 0; i < production.size(); ++i)
        production[i] = static_cast<unsigned char>(i);
    f.card->data[0x9F7F] = encodeTLV(0x9F7F, production);
    f.card->data[0x42]   = hex("4203112233");
    f.card->data[0x45]   = hex("AABB"); // Without its tag
    const auto protocol2 = hex("06092A864886FC6B040255");
    const auto protocol3 = hex("06092A864886FC6B040370");
    f.card->data[0x66]   = encodeTLV(
        0x66,
        encodeTLV(0x73,
                  join({hex("06072A864886FC6B01"),
                        encodeTLV(0x60, encodeTLV(0x06, hex("2A864886FC6B02020301"))),
                        encodeTLV(0x64, protocol2), encodeTLV(0x64, protocol3)})));
    info = f.commands->getCardInformation();
    EXPECT_EQ("2.3.1", info.version);
    ASSERT_EQ(2U, info.protocols.size());
    EXPECT_EQ(3, info.protocols[1].number);
    EXPECT_EQ(0x70, info.protocols[1].option);
    EXPECT_EQ(hex("0C0D0E0F"), info.chipSerialNumber);
    EXPECT_EQ(hex("112233"), info.issuerIdentificationNumber);
    EXPECT_EQ(hex("AABB"), info.cardImageNumber);

    EXPECT_THROW(f.commands->getKeyInformation(), CardException);
    f.card->data[0xE0] = hex("E012C00401FF8010C00402308810C00403FF8810");
    const auto keys    = f.commands->getKeyInformation();
    ASSERT_EQ(3U, keys.size());
    EXPECT_EQ(0xFF, keys[0].version);
    EXPECT_EQ(0x80, keys[0].type);
    EXPECT_EQ(16U, keys[2].length);
}

TEST(test_globalplatform, JCOPIdentification)
{
    Fixture f;
    // Nothing: not a JCOP card
    EXPECT_THROW(f.commands->identify(), CardException);

    // JCOP 3 and before
    f.card->data[0x0001] =
        join({hex("0002010300000000"), ByteVector(6), hex("01000000")});
    std::copy_n("NXH01A", 6, f.card->data[0x0001].begin() + 8);
    auto card = f.commands->identify();
    EXPECT_EQ("NXH01A", card.platform);
    EXPECT_EQ(hex("02"), card.patch);
    EXPECT_TRUE(card.isInitialized);
    f.card->data[0x0001][14] = 0;
    EXPECT_FALSE(f.commands->identify().isInitialized);

    // JCOP 4 and later
    const std::string platform = "J3R351029B411100";
    const auto build =
        join({ByteVector(platform.begin(), platform.end()), ByteVector(8, 0x01)});
    for (const unsigned char state : {0x00, 0x02})
    {
        f.card->data[0x00FE] = encodeTLV(
            0xFE,
            encodeTLV(0xDF28, join({encodeTLV(0x01, ByteVector(12, 0x22)),
                                    encodeTLV(0x02, ByteVector(8)),
                                    encodeTLV(0x03, build), encodeTLV(0x07, {state})})));
        card = f.commands->identify();
        EXPECT_EQ(platform, card.platform);
        EXPECT_EQ(build, card.platformBuild);
        EXPECT_EQ(state == 0, card.isInitialized);
    }
    f.commands->openSecureChannel(AES_KEYS());
    EXPECT_THROW(f.commands->identify(), LibLogicalAccessException);
}

TEST(test_globalplatform, LongTLV)
{
    for (const size_t size : {0x7F, 0x80, 0xFF, 0x100, 0xFFFF, 0x10000, 0x12345})
    {
        const auto list = bertlv::parseTLV(encodeTLV(0xC4, ByteVector(size, 0x01)));
        ASSERT_EQ(1U, list.size());
        EXPECT_EQ(size, list[0].value.size());
    }
}

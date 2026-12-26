#include <gtest/gtest.h>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocertificate.hpp>
#include <logicalaccess/plugins/cards/aliro/alirochip.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocrypto.hpp>
#include <logicalaccess/plugins/cards/aliro/alirotlv.hpp>
#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>
#include <logicalaccess/plugins/crypto/p256.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/aliroiso7816commands.hpp>

#include <algorithm>
#include <functional>

using namespace logicalaccess;
using aliro::encodeTLV;
using aliro::findTLV;
using aliro::parseTLV;

namespace
{
// 2024-06-03 00:00:00 UTC, a Monday
constexpr int64_t MONDAY = 1717372800;
constexpr int64_t HOUR   = 3600;
constexpr int64_t DAY    = 24 * HOUR;

ByteVector hex(const std::string &data)
{
    return BufferHelper::fromHexString(data);
}

ByteVector join(std::initializer_list<ByteVector> parts)
{
    ByteVector result;
    for (const auto &part : parts)
        result.insert(result.end(), part.begin(), part.end());
    return result;
}

ByteVector text(const std::string &value)
{
    return CborValue::encodeText(value);
}

ByteVector number(uint64_t value)
{
    return CborValue::encodeUnsigned(value);
}

ByteVector date(const std::string &value)
{
    return CborValue::encodeTag(0, text(value));
}

/// Signs documents for the tests.
struct Issuer
{
    aliro::KeyPair keys = aliro::generateKeyPair();

    // What the tests change
    std::string type             = ALIRO_ACCESS_DOCUMENT;
    std::string signedType       = ALIRO_ACCESS_DOCUMENT;
    bool timeRequired            = true;
    uint64_t iteration           = 0;
    std::string elementName      = "floor1";
    ByteVector elementValue      = CborValue::encodeMap({{number(0), number(1)}});
    bool changeElement           = false;
    ByteVector certificate; // Instead of the identifier of the key

    ByteVector getKeyId() const
    {
        const std::string label = "key-identifier";
        auto hash               = openssl::SHA256Hash(
            join({ByteVector(label.begin(), label.end()), keys.publicKey}));
        hash.resize(8);
        return hash;
    }

    /// The answer of the phone, with one document.
    ByteVector createResponse(const ByteVector &credential) const
    {
        const auto item = [this](const ByteVector &value) {
            return CborValue::encodeTag(
                24, CborValue::encodeBytes(CborValue::encodeMap(
                        {{text("1"), number(5)},
                         {text("2"), CborValue::encodeBytes(ByteVector(32, 0xAB))},
                         {text("3"), text(elementName)},
                         {text("4"), value}})));
        };
        const auto digest = CborValue::encodeBytes(openssl::SHA256Hash(item(elementValue)));

        auto validity = std::vector<std::pair<ByteVector, ByteVector>>{
            {text("1"), date("2024-06-01T00:00:00Z")},
            {text("2"), date("2024-06-01T00:00:00Z")},
            {text("3"), date("2025-06-01T00:00:00Z")}};
        if (iteration != 0)
            validity.emplace_back(text("5"), number(iteration));

        auto content = std::vector<std::pair<ByteVector, ByteVector>>{
            {text("1"), text("1.0")},
            {text("2"), text("SHA-256")},
            {text("3"), CborValue::encodeMap(
                            {{text(type), CborValue::encodeMap({{number(5), digest}})}})},
            {text("5"), text(signedType)},
            {text("6"), CborValue::encodeMap(validity)},
            {text("7"), CborValue::encodeBoolean(timeRequired)}};
        if (type == ALIRO_ACCESS_DOCUMENT)
        {
            const ByteVector x(credential.begin() + 1, credential.begin() + 33);
            const ByteVector y(credential.begin() + 33, credential.end());
            const auto key = CborValue::encodeMap({{number(1), number(2)},
                                                   {hex("20"), number(1)},
                                                   {hex("21"), CborValue::encodeBytes(x)},
                                                   {hex("22"), CborValue::encodeBytes(y)}});
            content.emplace_back(text("4"), CborValue::encodeMap({{text("1"), key}}));
        }
        const auto payload =
            CborValue::encodeTag(24, CborValue::encodeBytes(CborValue::encodeMap(content)));

        const auto header     = hex("A10126");
        const auto signedData = CborValue::encodeArray(
            {text("Signature1"), CborValue::encodeBytes(header), CborValue::encodeBytes({}),
             CborValue::encodeBytes(payload)});
        const auto keyInformation =
            certificate.empty()
                ? CborValue::encodeMap({{number(4), CborValue::encodeBytes(getKeyId())}})
                : CborValue::encodeMap({{number(33), CborValue::encodeBytes(certificate)}});
        const auto signature = CborValue::encodeArray(
            {CborValue::encodeBytes(header), keyInformation, CborValue::encodeBytes(payload),
             CborValue::encodeBytes(aliro::sign(keys.privateKey, signedData))});

        const auto value =
            changeElement ? CborValue::encodeMap({{number(0), number(2)}}) : elementValue;
        const auto issuerSigned = CborValue::encodeMap(
            {{text("1"),
              CborValue::encodeMap({{text(type), CborValue::encodeArray({item(value)})}})},
             {text("2"), signature}});
        const auto document =
            CborValue::encodeMap({{text("1"), issuerSigned}, {text("5"), text(type)}});
        return CborValue::encodeMap({{text("1"), text("1.0")},
                                     {text("2"), CborValue::encodeArray({document})},
                                     {text("3"), number(0)}});
    }

    AliroDocument createDocument(const ByteVector &credential) const
    {
        return AliroDocument::fromResponse(createResponse(credential)).at(0);
    }
};

/// A certificate that an Aliro reader or issuer can have.
ByteVector createCertificate(const aliro::KeyPair &issuer, const ByteVector &publicKey,
                             const std::string &end = "491231235959Z")
{
    // Built from its compressed form, then signed.
    const auto build = [&](const ByteVector &signature) {
        const auto data =
            join({encodeTLV(0x80, {0x12, 0x34}),
                  encodeTLV(0x83, ByteVector(end.begin(), end.end())),
                  encodeTLV(0x85, join({{0x00}, publicKey})),
                  encodeTLV(0x86, join({{0x00}, signature}))});
        return aliro::decompressCertificate(
            encodeTLV(0x30, join({encodeTLV(0x04, {0x00, 0x00}), encodeTLV(0x30, data)})),
            issuer.publicKey);
    };
    const auto body = parseTLV(parseTLV(build({0x01})).at(0).value).at(0).encoded;
    const auto raw  = aliro::sign(issuer.privateKey, body);
    ECDSASignature signature;
    signature.r.assign(raw.begin(), raw.begin() + 32);
    signature.s.assign(raw.begin() + 32, raw.end());
    return build(encodeECDSASignatureDER(signature));
}

/// A phone, on the other side of the reader. It only knows one reader.
class Phone : public ISO7816ReaderCardAdapter
{
  public:
    aliro::KeyPair credential = aliro::generateKeyPair();
    ByteVector groupPublicKey;       ///< The reader, or the issuer of its certificate
    bool readerHasCertificate = false;
    ByteVector persistentKey;        ///< Empty before the first transaction
    ByteVector mailbox = ByteVector(64, 0x00);
    unsigned short signaling = 0x0037;
    ByteVector documents;            ///< Answered to any request
    std::string versions = "0100";
    size_t answerSize    = 256;      ///< Longer answers are sent in several parts

    // Wrong behaviours
    bool wrongSignature = false;
    bool wrongTag       = false;
    bool refuseExchange = false;

    // What it received
    std::vector<unsigned char> received;
    int status       = -1;
    bool controlFlow = false;
    ByteVector lastRequest;

    ByteVector sendCommand(const ByteVector &command, long) override
    {
        EXPECT_LE(command.size(), 261U);
        const auto ins = command.at(1);
        if (ins == 0xC0)
            return nextPart();
        EXPECT_EQ(command.size() - 5 - (command[0] & 0x10 ? 0 : 1), command.at(4));
        chained_.insert(chained_.end(), command.begin() + 5,
                        command.begin() + 5 + command[4]);
        if (command[0] & 0x10)
            return {0x90, 0x00};
        ByteVector data;
        data.swap(chained_);
        received.push_back(ins);
        try
        {
            answer_ = process(ins, data);
        }
        catch (const std::exception &)
        {
            channel_.reset();
            return {0x69, 0x85};
        }
        return nextPart();
    }

  private:
    static void require(bool condition)
    {
        if (!condition)
            throw std::runtime_error("The phone refuses.");
    }

    ByteVector nextPart()
    {
        const size_t size = (std::min)(answer_.size(), answerSize);
        ByteVector part(answer_.begin(), answer_.begin() + size);
        answer_.erase(answer_.begin(), answer_.begin() + size);
        const auto left = static_cast<unsigned char>((std::min)(answer_.size(), size_t(0xFF)));
        return join({part, answer_.empty() ? ByteVector{0x90, 0x00} : ByteVector{0x61, left}});
    }

    ByteVector process(unsigned char ins, const ByteVector &data)
    {
        switch (ins)
        {
        case 0xA4: return select(data);
        case 0x80: return auth0(data);
        case 0xD1:
            certificate_ = data;
            return {};
        case 0x81: return auth1(data);
        case 0xC9: return exchange(data);
        case 0xC3: return envelope(data);
        case 0x3C:
            controlFlow = true;
            lastRequest = data;
            return {};
        default: require(false);
        }
        return {};
    }

    ByteVector select(const ByteVector &aid)
    {
        if (aid == hex("A000000909ACCE5502"))
        {
            stepUpSelected_ = true;
            return encodeTLV(0x6F, encodeTLV(0x84, aid));
        }
        require(aid == hex("A000000909ACCE5501"));
        proprietary_ = encodeTLV(
            0xA5, join({encodeTLV(0x80, {0x00, 0x00}), encodeTLV(0x5C, hex(versions)),
                        hex("7F6608020207D0020207D0")}));
        const auto device = encodeTLV(0xB7, join({encodeTLV(0x04, hex("A1B2C3")),
                                                  encodeTLV(0x80, {0x01}),
                                                  encodeTLV(0x81, {0x02})}));
        return encodeTLV(0x6F, join({encodeTLV(0x84, aid), proprietary_, device}));
    }

    ByteVector auth0(const ByteVector &data)
    {
        const auto fields = parseTLV(data);
        const auto value  = [&fields](unsigned short tag) { return findTLV(fields, tag)->value; };
        ephemeral_        = aliro::generateKeyPair();
        transaction_      = aliro::Transaction();
        transaction_.groupPublicKey         = groupPublicKey;
        transaction_.readerIdentifier       = value(0x4D);
        transaction_.readerEphemeralKey     = value(0x87);
        transaction_.deviceEphemeralKey     = ephemeral_.publicKey;
        transaction_.identifier             = value(0x4C);
        transaction_.flags                  = join({value(0x41), value(0x42)});
        transaction_.proprietaryInformation = proprietary_;
        transaction_.responseExtension = encodeTLV(0xB2, hex("30050403A1B2C3"));

        auto answer = encodeTLV(0x86, ephemeral_.publicKey);
        if (value(0x41)[0] & 0x01)
        {
            ByteVector cryptogram(64, 0x55);
            if (!persistentKey.empty())
            {
                const auto keys =
                    transaction_.deriveFastKeys(persistentKey, credential.publicKey);
                cryptogram = aliro::encryptGCM(
                    aliro::getDerivedKey(keys, 0), ByteVector(12, 0x00),
                    join({encodeSignaling(), encodeTLV(0x91, ByteVector(20, 0x00)),
                          encodeTLV(0x92, ByteVector(20, 0x00))}));
                channel_ = std::make_unique<aliro::SecureChannel>(
                    aliro::getDerivedKey(keys, 1), aliro::getDerivedKey(keys, 2));
            }
            answer = join({answer, encodeTLV(0x9D, cryptogram)});
        }
        return join({answer, transaction_.responseExtension});
    }

    ByteVector auth1(const ByteVector &data)
    {
        const auto fields = parseTLV(data);
        auto readerKey    = groupPublicKey;
        require(certificate_.empty() != readerHasCertificate);
        if (readerHasCertificate)
        {
            const auto certificate =
                aliro::decompressCertificate(certificate_, groupPublicKey);
            require(aliro::verifyCertificate(certificate, groupPublicKey));
            readerKey = aliro::getCertificatePublicKey(certificate);
            certificate_.clear();
        }
        require(aliro::verify(readerKey, transaction_.getReaderSignedData(),
                              findTLV(fields, 0x9E)->value));

        const auto shared = transaction_.deriveSharedKey(ephemeral_.privateKey,
                                                         transaction_.readerEphemeralKey);
        const auto keys   = transaction_.deriveStandardKeys(shared);
        channel_ = std::make_unique<aliro::SecureChannel>(aliro::getDerivedKey(keys, 0),
                                                          aliro::getDerivedKey(keys, 1));
        stepUpKey_    = aliro::getDerivedKey(keys, 2);
        persistentKey = transaction_.derivePersistentKey(shared, credential.publicKey);

        auto signature =
            aliro::sign(credential.privateKey, transaction_.getDeviceSignedData());
        if (wrongSignature)
            signature[10] ^= 0x01;
        const bool wantsKey = (findTLV(fields, 0x41)->value[0] & 0x01) != 0;
        auto answer         = channel_->encryptResponse(
            join({wantsKey ? encodeTLV(0x5A, credential.publicKey)
                           : encodeTLV(0x4E, aliro::getKeySlot(credential.publicKey)),
                  encodeTLV(0x9E, signature), encodeTLV(0x4B, {0xCA, 0xFE}),
                  encodeSignaling(),
                  encodeTLV(0x91, hex("323032342D30362D30315430303A30303A30305A"))}));
        if (wrongTag)
            answer.back() ^= 0x01;
        return answer;
    }

    ByteVector exchange(const ByteVector &data)
    {
        require(channel_ != nullptr);
        const auto plain = channel_->decryptCommand(data);
        lastRequest      = plain;
        if (refuseExchange)
        {
            const auto refusal = channel_->encryptResponse(hex("00020001"));
            channel_.reset();
            return refusal;
        }
        ByteVector answer;
        for (const auto &item : parseTLV(plain))
        {
            if (item.tag == 0x97)
                status = item.value[0] << 8 | item.value[1];
            if (item.tag != 0xBA)
                continue;
            for (const auto &request : parseTLV(item.value))
            {
                const auto &value = request.value;
                if (request.tag == 0x87)
                {
                    const size_t offset = value[0] << 8 | value[1];
                    const size_t size   = value[2] << 8 | value[3];
                    answer = join({answer, {value[2], value[3]},
                                   ByteVector(mailbox.begin() + offset,
                                              mailbox.begin() + offset + size)});
                }
                else if (request.tag == 0x8A)
                    std::copy(value.begin() + 2, value.end(),
                              mailbox.begin() + (value[0] << 8 | value[1]));
            }
        }
        return channel_->encryptResponse(join({answer, hex("00020000")}));
    }

    ByteVector envelope(const ByteVector &data)
    {
        require(stepUpSelected_ == ((signaling & 0x04) != 0));
        if (!inStepUp_)
            channel_ = std::make_unique<aliro::SecureChannel>(
                aliro::deriveStepUpKey(stepUpKey_, true),
                aliro::deriveStepUpKey(stepUpKey_, false));
        inStepUp_          = true;
        const auto message = CborValue::decode(parseTLV(data).at(0).value);
        lastRequest        = channel_->decryptCommand(message.get("data").getBytes());
        return encodeTLV(0x53, CborValue::encodeMap(
                                   {{text("data"), CborValue::encodeBytes(
                                                       channel_->encryptResponse(documents))}}));
    }

    ByteVector encodeSignaling() const
    {
        return encodeTLV(0x5E, {static_cast<unsigned char>(signaling >> 8),
                                static_cast<unsigned char>(signaling)});
    }

    ByteVector chained_;
    ByteVector answer_;
    ByteVector proprietary_;
    ByteVector certificate_;
    aliro::KeyPair ephemeral_;
    aliro::Transaction transaction_;
    std::unique_ptr<aliro::SecureChannel> channel_;
    ByteVector stepUpKey_;
    bool stepUpSelected_ = false;
    bool inStepUp_       = false;
};

/// Signs with a key that it doesn't give, as a PKCS#11 token or a TPM.
class SigningStorage : public KeyStorage
{
  public:
    explicit SigningStorage(ByteVector privateKey)
        : privateKey_(std::move(privateKey))
    {
    }

    KeyStorageType getType() const override { return KST_PKCS; }
    std::string getDefaultXmlNodeName() const override { return "SigningStorage"; }
    bool supportsECDSA() const override { return true; }

    ByteVector ecdsaSign(const ByteVector &digest, std::shared_ptr<Key>) override
    {
        ++signatures;
        EXCEPTION_ASSERT_WITH_LOG(!fails, LibLogicalAccessException, "Token removed");
        return p256::sign(privateKey_, digest);
    }

    ByteVector getECPublicKey(std::shared_ptr<Key>) override
    {
        return p256::getPublicKey(privateKey_);
    }

    int signatures = 0;
    bool fails     = false;

  private:
    const ByteVector privateKey_;
};

class AliroTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        commands->setReaderCardAdapter(phone);
        const auto keys             = aliro::generateKeyPair();
        identity.privateKey         = std::make_shared<P256Key>(keys.privateKey);
        identity.groupIdentifier    = ByteVector(16, 0x11);
        identity.groupSubIdentifier = ByteVector(16, 0x22);
        phone->groupPublicKey       = keys.publicKey;
    }

    AliroCredential authenticate(const AliroAuthenticationOptions &options = {})
    {
        commands->selectApplication();
        return commands->authenticate(identity, options);
    }

    /// Another transaction, with a phone that is presented again.
    void presentAgain()
    {
        auto next           = std::make_shared<Phone>();
        next->credential    = phone->credential;
        next->persistentKey = phone->persistentKey;
        next->groupPublicKey = phone->groupPublicKey;
        phone               = next;
        commands->setReaderCardAdapter(phone);
    }

    std::shared_ptr<Phone> phone = std::make_shared<Phone>();
    std::shared_ptr<AliroISO7816Commands> commands =
        std::make_shared<AliroISO7816Commands>();
    AliroReaderIdentity identity;
};
}

TEST_F(AliroTest, StandardTransaction)
{
    const auto application = commands->selectApplication();
    EXPECT_EQ((std::vector<unsigned short>{0x0100}), application.versions);
    EXPECT_EQ(hex("A1B2C3"), application.vendorId);
    EXPECT_EQ(hex("02"), application.firmwareVersion);

    const auto credential = commands->authenticate(identity);
    EXPECT_EQ(phone->credential.publicKey, credential.publicKey);
    EXPECT_EQ(phone->persistentKey, credential.persistentKey);
    EXPECT_FALSE(credential.fast);
    EXPECT_EQ(0x0037, credential.signaling);
    EXPECT_EQ("2024-06-01T00:00:00Z", credential.accessDocumentDate);
    EXPECT_EQ("", credential.revocationDocumentDate);
    EXPECT_EQ(hex("CAFE"), credential.mailboxSubset);
    EXPECT_THROW(commands->authenticate(identity), LibLogicalAccessException);

    commands->writeMailbox(2, hex("010203"));
    EXPECT_EQ(hex("0000010203000000"), commands->readMailbox(0, 8));
    commands->finish(AliroReaderStatus::UNSECURE);
    EXPECT_EQ(0x0101, phone->status);
    EXPECT_FALSE(phone->controlFlow);
    EXPECT_EQ((std::vector<unsigned char>{0xA4, 0x80, 0x81, 0xC9, 0xC9, 0xC9}),
              phone->received);

    EXPECT_THROW(commands->finish(AliroReaderStatus::SECURE), LibLogicalAccessException);
    EXPECT_THROW(commands->readMailbox(0, 8), LibLogicalAccessException);
}

TEST_F(AliroTest, ReaderKeyInAKeyStorage)
{
    const auto storage  = std::make_shared<SigningStorage>(identity.privateKey->getData());
    identity.privateKey = std::make_shared<P256Key>();
    EXPECT_THROW(authenticate(), LibLogicalAccessException) << "No key";
    identity.privateKey->setKeyStorage(storage);
    EXPECT_EQ(phone->credential.publicKey, authenticate().publicKey);
    EXPECT_EQ(1, storage->signatures);

    storage->fails = true;
    presentAgain();
    EXPECT_THROW(authenticate(), LibLogicalAccessException);
    EXPECT_THROW(commands->requestDocuments("aliro-a", {}), LibLogicalAccessException);
    storage->fails = false;
    presentAgain();
    EXPECT_EQ(phone->credential.publicKey, authenticate().publicKey);

    identity.privateKey = nullptr;
    presentAgain();
    EXPECT_THROW(authenticate(), LibLogicalAccessException);
}

TEST_F(AliroTest, FastTransaction)
{
    AliroAuthenticationOptions options;
    options.knownCredentials.push_back(
        {aliro::generateKeyPair().publicKey, ByteVector(32, 0x01)});
    // The first time, the phone isn't known.
    const auto first = authenticate(options);
    EXPECT_FALSE(first.fast);
    commands->finish(AliroReaderStatus::UNSECURE);

    presentAgain();
    options.knownCredentials.push_back({first.publicKey, first.persistentKey});
    const auto second = authenticate(options);
    EXPECT_TRUE(second.fast);
    EXPECT_EQ(phone->credential.publicKey, second.publicKey);
    EXPECT_EQ(first.persistentKey, second.persistentKey);
    EXPECT_EQ("", second.accessDocumentDate);
    EXPECT_THROW(commands->requestDocuments(ALIRO_ACCESS_DOCUMENT, {"floor1"}),
                 LibLogicalAccessException);
    commands->finish(AliroReaderStatus::UNSECURE);
    EXPECT_EQ((std::vector<unsigned char>{0xA4, 0x80, 0xC9}), phone->received);

    presentAgain();
    options.allowFast = false;
    EXPECT_FALSE(authenticate(options).fast);
}

TEST_F(AliroTest, ReaderCertificate)
{
    const auto issuer           = aliro::generateKeyPair();
    identity.certificate        = createCertificate(issuer, phone->groupPublicKey);
    identity.issuerPublicKey    = issuer.publicKey;
    phone->groupPublicKey       = issuer.publicKey;
    phone->readerHasCertificate = true;
    EXPECT_EQ(phone->credential.publicKey, authenticate().publicKey);
    EXPECT_EQ((std::vector<unsigned char>{0xA4, 0x80, 0xD1, 0x81}), phone->received);

    // The certificate of another key, then of another issuer
    commands->selectApplication();
    auto other       = identity;
    other.privateKey = std::make_shared<P256Key>(aliro::generateKeyPair().privateKey);
    EXPECT_THROW(commands->authenticate(other), LibLogicalAccessException);
    other                 = identity;
    other.issuerPublicKey = aliro::generateKeyPair().publicKey;
    EXPECT_THROW(commands->authenticate(other), LibLogicalAccessException);
    other.issuerPublicKey.clear();
    EXPECT_THROW(commands->authenticate(other), LibLogicalAccessException);
}

TEST_F(AliroTest, KeySlot)
{
    AliroAuthenticationOptions options;
    options.useKeySlot       = true;
    options.knownCredentials = {{aliro::generateKeyPair().publicKey, {}},
                                {phone->credential.publicKey, {}}};
    EXPECT_EQ(phone->credential.publicKey, authenticate(options).publicKey);

    presentAgain();
    options.knownCredentials.pop_back();
    EXPECT_THROW(authenticate(options), LibLogicalAccessException);
    EXPECT_EQ(0x0001, phone->status);
}

TEST_F(AliroTest, WrongPhones)
{
    // Its signature is wrong.
    phone->wrongSignature = true;
    EXPECT_THROW(authenticate(), LibLogicalAccessException);
    EXPECT_EQ(0x0004, phone->status);
    EXPECT_THROW(commands->finish(AliroReaderStatus::UNSECURE), LibLogicalAccessException);

    // Its answer was changed.
    presentAgain();
    phone->wrongTag = true;
    EXPECT_THROW(authenticate(), LibLogicalAccessException);

    // It doesn't know this reader.
    presentAgain();
    const auto readerPublicKey = phone->groupPublicKey;
    phone->groupPublicKey      = aliro::generateKeyPair().publicKey;
    EXPECT_THROW(authenticate(), CardException);
    EXPECT_TRUE(phone->controlFlow);
    EXPECT_EQ(-1, phone->status);

    // It is too recent.
    presentAgain();
    phone->versions = "0200";
    EXPECT_THROW(commands->selectApplication(), LibLogicalAccessException);
    EXPECT_EQ(hex("410100420127"), phone->lastRequest);
    EXPECT_THROW(commands->authenticate(identity), LibLogicalAccessException);

    // It refuses a request: it then has no keys any more.
    presentAgain();
    phone->groupPublicKey = readerPublicKey;
    authenticate();
    phone->refuseExchange = true;
    EXPECT_THROW(commands->readMailbox(0, 1), CardException);
    EXPECT_TRUE(phone->controlFlow);
}

TEST_F(AliroTest, AccessDocument)
{
    Issuer issuer;
    // Long enough to need several answers.
    issuer.elementValue = CborValue::encodeMap(
        {{number(0), number(1)},
         {number(1), CborValue::encodeBytes(hex("0102"))},
         {number(5),
          CborValue::encodeMap(
              {{number(0xA1B2C3),
                CborValue::encodeArray({CborValue::encodeArray(
                    {number(1), number(1), CborValue::encodeBytes(ByteVector(600, 0))})})}})}});
    phone->documents  = issuer.createResponse(phone->credential.publicKey);
    phone->answerSize = 100;

    const auto credential = authenticate();
    // Two commands are needed for this request.
    std::vector<std::string> names = {"floor1"};
    for (char c = 'a'; c <= 'j'; ++c)
        names.push_back(std::string(30, c));
    auto documents = commands->requestDocuments(ALIRO_ACCESS_DOCUMENT, names);
    ASSERT_EQ(1U, documents.size());
    EXPECT_EQ((std::vector<unsigned char>{0xA4, 0x80, 0x81, 0xA4, 0xC3}), phone->received);
    const auto request = CborValue::decode(phone->lastRequest);
    const auto items   = CborValue::decode(
        request.get("2").getArray().at(0).get("1").getTagged(24).getBytes());
    EXPECT_EQ("aliro-a", items.get("5").getText());
    EXPECT_EQ(11U, items.get("1").get("aliro-a").getMap().size());

    const auto time = AliroTime::fromUTC(MONDAY);
    auto &document  = documents[0];
    EXPECT_THROW(document.getElements(), LibLogicalAccessException);
    EXPECT_THROW(document.isAllowed("floor1", AliroAction::UNSECURE, time),
                 LibLogicalAccessException);
    document.verify({{issuer.keys.publicKey}, {}}, credential.publicKey, time);
    EXPECT_TRUE(document.isAllowed("floor1", AliroAction::UNSECURE, time));
    EXPECT_FALSE(document.isAllowed("floor2", AliroAction::UNSECURE, time));

    // The mailbox isn't available any more, but the end is told in the new channel.
    EXPECT_THROW(commands->readMailbox(0, 1), LibLogicalAccessException);
    EXPECT_THROW(commands->requestDocuments("other", {"floor1"}), LibLogicalAccessException);
    commands->finish(AliroReaderStatus::UNSECURE);
    EXPECT_EQ(0x0101, phone->status);
}

TEST(test_aliro, DocumentVerification)
{
    const auto credential = aliro::generateKeyPair().publicKey;
    const auto time       = AliroTime::fromUTC(MONDAY);
    Issuer issuer;
    const AliroTrustedIssuers trusted = {{issuer.keys.publicKey}, {}};
    const auto isValid = [&](const Issuer &from, const AliroTime &now, uint64_t iteration) {
        auto document = from.createDocument(credential);
        try
        {
            document.verify(trusted, credential, now, iteration);
        }
        catch (const LibLogicalAccessException &)
        {
        }
        return document.isVerified();
    };
    EXPECT_TRUE(isValid(issuer, time, 0));

    // Who signs, and for whom
    EXPECT_FALSE(isValid(Issuer(), time, 0));
    auto forged           = issuer;
    forged.keys.privateKey = aliro::generateKeyPair().privateKey;
    EXPECT_FALSE(isValid(forged, time, 0));
    auto document = issuer.createDocument(aliro::generateKeyPair().publicKey);
    EXPECT_THROW(document.verify(trusted, credential, time), LibLogicalAccessException);

    // Content
    auto changed          = issuer;
    changed.changeElement = true;
    EXPECT_FALSE(isValid(changed, time, 0));
    changed            = issuer;
    changed.signedType = ALIRO_REVOCATION_DOCUMENT;
    EXPECT_FALSE(isValid(changed, time, 0));

    // Dates
    EXPECT_FALSE(isValid(issuer, AliroTime::fromUTC(MONDAY - 3 * DAY), 0));
    EXPECT_FALSE(isValid(issuer, AliroTime::fromUTC(MONDAY + 365 * DAY), 0));
    EXPECT_FALSE(isValid(issuer, AliroTime::unknown(), 0));
    auto timeless         = issuer;
    timeless.timeRequired = false;
    EXPECT_TRUE(isValid(timeless, AliroTime::unknown(), 0));

    // Iterations
    auto old      = issuer;
    old.iteration = 10;
    EXPECT_TRUE(isValid(old, time, 5));
    EXPECT_TRUE(isValid(old, time, 17));
    EXPECT_FALSE(isValid(old, time, 18));
    old.type = old.signedType = ALIRO_REVOCATION_DOCUMENT;
    EXPECT_TRUE(isValid(old, time, 10));
    EXPECT_FALSE(isValid(old, time, 11));
}

TEST(test_aliro, DocumentWithCertificate)
{
    const auto credential = aliro::generateKeyPair().publicKey;
    const auto authority  = aliro::generateKeyPair();
    const auto time       = AliroTime::fromUTC(MONDAY);
    Issuer issuer;
    issuer.certificate = createCertificate(authority, issuer.keys.publicKey);
    const AliroTrustedIssuers trusted = {{}, {aliro::generateKeyPair().publicKey,
                                              authority.publicKey}};
    auto document = issuer.createDocument(credential);
    document.verify(trusted, credential, time);
    EXPECT_EQ(issuer.keys.publicKey, document.getIssuerPublicKey());

    EXPECT_THROW(document.verify({{}, {aliro::generateKeyPair().publicKey}}, credential, time),
                 LibLogicalAccessException);
    EXPECT_FALSE(document.isVerified());

    // It ended before the current time, then before the signature.
    for (const std::string end : {"240602000000Z", "240501000000Z"})
    {
        issuer.certificate = createCertificate(authority, issuer.keys.publicKey, end);
        document           = issuer.createDocument(credential);
        EXPECT_THROW(document.verify(trusted, credential, time), LibLogicalAccessException);
    }
}

TEST(test_aliro, AccessRules)
{
    const auto time  = AliroTime::fromUTC(MONDAY);
    const auto parse = [](std::vector<std::pair<ByteVector, ByteVector>> fields) {
        fields.emplace_back(number(0), number(1));
        return AliroAccessData::fromElement(CborValue::decode(CborValue::encodeMap(fields)));
    };
    const auto rule = [](std::vector<std::pair<ByteVector, ByteVector>> fields) {
        return std::make_pair(number(2),
                              CborValue::encodeArray({CborValue::encodeMap(fields)}));
    };
    const auto period = [](int64_t begin, int64_t end) {
        return CborValue::encodeMap(
            {{number(0), number(begin)}, {number(1), number(end)}, {number(3), number(1)}});
    };

    EXPECT_TRUE(parse({}).isAllowed(AliroAction::UNSECURE, time));
    const auto momentary = parse({rule({{number(0), number(8)}})});
    EXPECT_TRUE(momentary.isAllowed(AliroAction::MOMENTARY_UNSECURE, time));
    EXPECT_FALSE(momentary.isAllowed(AliroAction::UNSECURE, time));

    // All the day, except the second hour
    const auto schedules =
        std::make_pair(number(3), CborValue::encodeArray(
                                      {period(MONDAY, MONDAY + DAY),
                                       period(MONDAY + HOUR, MONDAY + 2 * HOUR)}));
    const auto access = parse({rule({{number(1), number(1)}, {number(2), number(2)}}),
                               schedules});
    const auto isAllowed = [&access](int64_t now) {
        return access.isAllowed(AliroAction::UNSECURE, AliroTime::fromUTC(now));
    };
    EXPECT_FALSE(isAllowed(MONDAY - 1));
    EXPECT_TRUE(isAllowed(MONDAY));
    EXPECT_FALSE(isAllowed(MONDAY + HOUR));
    EXPECT_TRUE(isAllowed(MONDAY + 2 * HOUR));
    EXPECT_FALSE(isAllowed(MONDAY + DAY));
    EXPECT_FALSE(access.isAllowed(AliroAction::UNSECURE, AliroTime::unknown()));
    // A missing schedule
    EXPECT_FALSE(parse({rule({{number(2), number(4)}}), schedules})
                     .isAllowed(AliroAction::UNSECURE, time));

    // Rules of the reader, and extensions
    EXPECT_FALSE(parse({{number(4), CborValue::encodeArray({number(1)})}})
                     .isAllowed(AliroAction::UNSECURE, time));
    EXPECT_FALSE(parse({{number(6), CborValue::encodeMap({})}})
                     .isAllowed(AliroAction::UNSECURE, time));

    EXPECT_THROW(AliroAccessData::fromElement(CborValue::decode(hex("A10002"))),
                 LibLogicalAccessException);
}

TEST(test_aliro, Schedules)
{
    using State   = AliroSchedule::State;
    using Pattern = AliroSchedule::Pattern;
    AliroSchedule schedule;
    schedule.start    = static_cast<uint32_t>(MONDAY + 8 * HOUR);
    schedule.isUTC    = true;
    schedule.duration = 10 * HOUR;
    schedule.interval = 1;
    schedule.pattern  = Pattern::WEEKLY;
    schedule.mask     = 0x1F;
    const auto at     = [&schedule](int64_t day, int64_t hour) {
        return schedule.getState(AliroTime::fromUTC(MONDAY + day * DAY + hour * HOUR));
    };
    EXPECT_EQ(State::INACTIVE, at(0, 7));
    EXPECT_EQ(State::ACTIVE, at(0, 8));
    EXPECT_EQ(State::INACTIVE, at(0, 18));
    EXPECT_EQ(State::ACTIVE, at(4, 17));
    EXPECT_EQ(State::INACTIVE, at(5, 12)); // Saturday
    EXPECT_EQ(State::ACTIVE, at(7, 12));

    // Every other week, during the night
    schedule.interval = 2;
    schedule.duration = 20 * HOUR;
    EXPECT_EQ(State::ACTIVE, at(5, 3)); // Since Friday
    EXPECT_EQ(State::INACTIVE, at(7, 12));
    EXPECT_EQ(State::ACTIVE, at(14, 12));

    schedule.hasEnd = true;
    schedule.end    = static_cast<uint32_t>(MONDAY + 10 * DAY);
    EXPECT_EQ(State::INACTIVE, at(14, 12));
    schedule.hasEnd = false;

    schedule.pattern  = Pattern::DAILY;
    schedule.interval = 3;
    schedule.duration = HOUR;
    EXPECT_EQ(State::ACTIVE, at(3, 8));
    EXPECT_EQ(State::INACTIVE, at(3, 9));
    EXPECT_EQ(State::INACTIVE, at(4, 8));

    // Local time
    schedule.isUTC = false;
    EXPECT_EQ(State::ACTIVE, schedule.getState(AliroTime::fromUTC(MONDAY + 6 * HOUR, 2 * HOUR)));

    schedule.pattern = Pattern::MONTHLY_BY_DATE;
    EXPECT_EQ(State::UNKNOWN, at(0, 8));

    const auto now = AliroTime::now();
    EXPECT_TRUE(now.known);
    EXPECT_LE(std::abs(now.local - now.utc), 14 * HOUR);
    EXPECT_EQ(0, (now.local - now.utc) % (15 * 60));
}

TEST(test_aliro, Cbor)
{
    // Examples of RFC 8949
    EXPECT_EQ(1000000000000U, CborValue::decode(hex("1B000000E8D4A51000")).getUnsigned());
    EXPECT_EQ(-1000, CborValue::decode(hex("3903E7")).getInteger());
    EXPECT_EQ("IETF", CborValue::decode(hex("6449455446")).getText());
    EXPECT_EQ(2, CborValue::decode(hex("A201020304")).get(1).getInteger());
    EXPECT_EQ(hex("1903E8"), CborValue::encodeUnsigned(1000));
    EXPECT_EQ(hex("1A000F4240"), CborValue::encodeUnsigned(1000000));
    EXPECT_EQ(hex("1B000000E8D4A51000"), CborValue::encodeUnsigned(1000000000000));

    // Truncated, followed by other data, twice the same key, indefinite, float, type
    for (const std::string data : {"", "19", "4401", "9BFFFFFFFFFFFFFFFF", "0101",
                                   "A201020103", "5F42010243030405FF", "F93C00", "A101"})
        EXPECT_THROW(CborValue::decode(hex(data)), LibLogicalAccessException) << data;
    EXPECT_THROW(CborValue::decode(ByteVector(10000, 0x81)), LibLogicalAccessException);
    EXPECT_THROW(CborValue::decode({0x01}).getText(), LibLogicalAccessException);
    EXPECT_THROW(CborValue::decode({0xA0}).get("1"), LibLogicalAccessException);
}

TEST(test_aliro, TruncatedData)
{
    const auto response = Issuer().createResponse(aliro::generateKeyPair().publicKey);
    for (size_t size = 0; size < response.size(); ++size)
        EXPECT_THROW(AliroDocument::fromResponse(
                         ByteVector(response.begin(), response.begin() + size)),
                     LibLogicalAccessException);
    for (const std::string data : {"41", "4102AA", "7F", "418400000001AA", "418201"})
        EXPECT_THROW(parseTLV(hex(data)), LibLogicalAccessException) << data;
}

TEST(test_aliro, KeyDerivation)
{
    // First example of RFC 5869
    EXPECT_EQ(hex("3CB25F25FAACD57A90434F64D0362F2A2D2D0A90CF1A5A4C5DB02D56ECC4C5BF34007208D5B8"
                  "87185865"),
              aliro::hkdf(ByteVector(22, 0x0B), hex("000102030405060708090A0B0C"),
                          hex("F0F1F2F3F4F5F6F7F8F9"), 42));
}

/**
 * \file aliroiso7816commands.cpp
 * \brief Aliro ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/aliroiso7816commands.hpp>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocertificate.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocrypto.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/ecdsa_crypto_service.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
constexpr unsigned char CLA_ISO      = 0x00;
constexpr unsigned char CLA_ALIRO    = 0x80;
constexpr unsigned char CLA_CHAINING = 0x10; // More data follow

constexpr unsigned char INS_CONTROL_FLOW = 0x3C;
constexpr unsigned char INS_AUTH0        = 0x80;
constexpr unsigned char INS_AUTH1        = 0x81;
constexpr unsigned char INS_SELECT       = 0xA4;
constexpr unsigned char INS_GET_RESPONSE = 0xC0;
constexpr unsigned char INS_ENVELOPE     = 0xC3;
constexpr unsigned char INS_EXCHANGE     = 0xC9;
constexpr unsigned char INS_LOAD_CERT    = 0xD1;

const ByteVector EXPEDITED_AID = {0xA0, 0x00, 0x00, 0x09, 0x09, 0xAC, 0xCE, 0x55, 0x01};
const ByteVector STEP_UP_AID   = {0xA0, 0x00, 0x00, 0x09, 0x09, 0xAC, 0xCE, 0x55, 0x02};

constexpr unsigned short VERSION_1_0 = 0x0100;

constexpr size_t MAX_APDU_DATA      = 255;
constexpr size_t MAX_DATA           = 2000; // That every phone accepts
constexpr size_t IDENTIFIER_SIZE    = 16;
constexpr size_t SIGNATURE_SIZE     = 64;
constexpr size_t CRYPTOGRAM_SIZE    = 64;
constexpr size_t MAILBOX_WRITE_SIZE = 1024;

void check(bool condition, const std::string &message)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException, message);
}

const ByteVector &getValue(const std::vector<aliro::TLVData> &list, unsigned short tag,
                           size_t size)
{
    const auto item = aliro::findTLV(list, tag);
    check(item && item->value.size() == size, "Unexpected answer of the Aliro phone.");
    return item->value;
}

void append(ByteVector &data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
}

void addUint16(ByteVector &data, size_t value)
{
    data.push_back(static_cast<unsigned char>(value >> 8));
    data.push_back(static_cast<unsigned char>(value));
}

size_t readUint16(const ByteVector &data, size_t offset)
{
    check(offset + 2 <= data.size(), "Truncated answer of the Aliro phone.");
    return static_cast<size_t>(data[offset]) << 8 | data[offset + 1];
}

/// A date is 20 characters, or zeros if there is none.
std::string readDate(const std::vector<aliro::TLVData> &list, unsigned short tag)
{
    const auto item = aliro::findTLV(list, tag);
    if (!item || std::all_of(item->value.begin(), item->value.end(),
                             [](unsigned char c) { return c == 0; }))
        return "";
    return std::string(item->value.begin(), item->value.end());
}

void checkIdentity(const AliroReaderIdentity &identity)
{
    check(identity.groupIdentifier.size() == IDENTIFIER_SIZE &&
              identity.groupSubIdentifier.size() == IDENTIFIER_SIZE,
          "The identifiers of an Aliro reader have 16 bytes.");
    check(identity.privateKey != nullptr, "The private key of the Aliro reader is missing.");
    check(identity.certificate.empty() == identity.issuerPublicKey.empty(),
          "The certificate of an Aliro reader needs the public key of its issuer.");
}
}

struct AliroISO7816Commands::Session
{
    ~Session()
    {
        security::secureZeroBuffer(stepUpKey);
    }

    AliroApplication application;
    bool authenticated       = false;
    unsigned short signaling = 0;
    std::unique_ptr<aliro::SecureChannel> channel;
    ByteVector stepUpKey; /**< Empty after a fast authentication */
    bool stepUp = false;  /**< The channel is the one of the documents */

    /// Told to the phone if the current part of the transaction fails.
    AliroReaderStatus error = AliroReaderStatus::INVALID_DATA_FORMAT;
};

AliroISO7816Commands::AliroISO7816Commands()
    : AliroCommands(CMD_ALIROISO7816)
{
}

AliroISO7816Commands::~AliroISO7816Commands() = default;

std::shared_ptr<ISO7816ReaderCardAdapter> AliroISO7816Commands::getAdapter() const
{
    const auto adapter =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    check(adapter != nullptr, "The Aliro commands need an ISO7816 reader.");
    return adapter;
}

aliro::KeyPair AliroISO7816Commands::createEphemeralKeys() const
{
    return aliro::generateKeyPair();
}

ByteVector AliroISO7816Commands::createTransactionIdentifier() const
{
    return RandomHelper::bytes(IDENTIFIER_SIZE);
}

void AliroISO7816Commands::run(const std::function<void()> &part)
{
    session_->error = AliroReaderStatus::INVALID_DATA_FORMAT;
    try
    {
        part();
    }
    catch (...)
    {
        abort();
        throw;
    }
}

void AliroISO7816Commands::abort()
{
    try
    {
        if (session_->channel)
        {
            ByteVector status;
            addUint16(status, static_cast<unsigned short>(session_->error));
            exchange(aliro::encodeTLV(0x97, status));
        }
        else
            transmit(CLA_ALIRO, INS_CONTROL_FLOW, {0x41, 0x01, 0x00, 0x42, 0x01, 0x00});
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::WARNINGS) << "Can't tell the phone that the transaction failed : "
                                << e.what();
    }
    session_.reset();
}

ByteVector AliroISO7816Commands::transmit(unsigned char cla, unsigned char ins,
                                          const ByteVector &data)
{
    try
    {
        ISO7816Response response;
        size_t offset = 0;
        bool isLast   = false;
        while (!isLast)
        {
            const size_t size = (std::min)(data.size() - offset, MAX_APDU_DATA);
            isLast            = offset + size == data.size();
            ByteVector command = {
                static_cast<unsigned char>(isLast ? cla : cla | CLA_CHAINING), ins,
                static_cast<unsigned char>(ins == INS_SELECT ? 0x04 : 0x00), 0x00,
                static_cast<unsigned char>(size)};
            command.insert(command.end(), data.begin() + offset, data.begin() + offset + size);
            if (isLast)
                command.push_back(0x00);
            response = getAdapter()->sendAPDUCommand(command);
            offset += size;
            EXCEPTION_ASSERT_WITH_LOG(isLast || response.getSW1() == 0x90, CardException,
                                      "The Aliro phone refused a command.");
        }

        ByteVector answer = response.getData();
        while (response.getSW1() == 0x61)
        {
            const auto remaining = response.getSW2();
            response = getAdapter()->sendAPDUCommand(cla, INS_GET_RESPONSE, 0x00, 0x00, remaining);
            EXCEPTION_ASSERT_WITH_LOG(!response.getData().empty() && answer.size() <= 0xFFFF,
                                      CardException,
                                      "Cannot get the answer of the Aliro phone.");
            append(answer, response.getData());
        }
        EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                                  CardException, "The Aliro phone refused a command.");
        return answer;
    }
    catch (...)
    {
        // After an error, the phone forgets the keys.
        if (session_)
            session_->channel.reset();
        throw;
    }
}

ByteVector AliroISO7816Commands::exchange(const ByteVector &data)
{
    const auto answer = session_->channel->decryptResponse(
        transmit(CLA_ALIRO, INS_EXCHANGE, session_->channel->encryptCommand(data)));

    // Each result has its length, the last one is the status.
    ByteVector result;
    size_t offset = 0;
    while (true)
    {
        const size_t size = readUint16(answer, offset);
        offset += 2;
        check(size <= answer.size() - offset, "Truncated answer of the Aliro phone.");
        if (offset + size == answer.size())
        {
            const auto status = size == 2 ? readUint16(answer, offset) : 0xFFFF;
            if (status != 0)
                session_->channel.reset();
            EXCEPTION_ASSERT_WITH_LOG(status == 0, CardException,
                                      "The Aliro phone refused a request.");
            return result;
        }
        result.insert(result.end(), answer.begin() + offset, answer.begin() + offset + size);
        offset += size;
    }
}

AliroApplication AliroISO7816Commands::selectApplication()
{
    session_.reset();
    const auto answer = transmit(CLA_ISO, INS_SELECT, EXPEDITED_AID);

    session_ = std::make_unique<Session>();
    run([this, &answer]() {
        auto &application  = session_->application;
        const auto outer   = aliro::parseTLV(answer);
        const auto control = aliro::findTLV(outer, 0x6F);
        check(control != nullptr, "Unexpected answer of the Aliro phone.");
        const auto fields = aliro::parseTLV(control->value);
        check(getValue(fields, 0x84, EXPEDITED_AID.size()) == EXPEDITED_AID,
              "The phone selected another application.");
        const auto proprietary = aliro::findTLV(fields, 0xA5);
        check(proprietary != nullptr, "Unexpected answer of the Aliro phone.");
        application.proprietaryInformation = proprietary->encoded;

        const auto informations = aliro::parseTLV(proprietary->value);
        const auto versions     = aliro::findTLV(informations, 0x5C);
        check(getValue(informations, 0x80, 2) == ByteVector({0x00, 0x00}) && versions &&
                  versions->value.size() % 2 == 0,
              "Unexpected answer of the Aliro phone.");
        for (size_t i = 0; i < versions->value.size(); i += 2)
            application.versions.push_back(
                static_cast<unsigned short>(readUint16(versions->value, i)));

        if (const auto device = aliro::findTLV(fields, 0xB7))
        {
            const auto descriptor = aliro::parseTLV(device->value);
            const auto read       = [&descriptor](unsigned short tag) {
                const auto item = aliro::findTLV(descriptor, tag);
                return item ? item->value : ByteVector();
            };
            application.vendorId        = read(0x04);
            application.productId       = read(0x80);
            application.firmwareVersion = read(0x81);
        }
    });

    const auto application = session_->application;
    if (std::find(application.versions.begin(), application.versions.end(), VERSION_1_0) ==
        application.versions.end())
    {
        try
        {
            transmit(CLA_ALIRO, INS_CONTROL_FLOW, {0x41, 0x01, 0x00, 0x42, 0x01, 0x27});
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::WARNINGS) << "Can't tell the phone its version : " << e.what();
        }
        session_.reset();
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The phone doesn't support Aliro 1.0.");
    }
    return application;
}

AliroCredential AliroISO7816Commands::authenticate(const AliroReaderIdentity &identity,
                                                   const AliroAuthenticationOptions &options)
{
    check(session_ && !session_->authenticated,
          "Select the Aliro application before the authentication.");
    checkIdentity(identity);
    const auto chip            = getChip();
    const auto privateKey      = bindKeyStorage(
        identity.privateKey, chip ? chip->getKeyStorageContextProvider() : nullptr);
    const auto readerPublicKey = ECDSACryptoService().getPublicKey(privateKey);
    ByteVector certificate;
    if (!identity.certificate.empty())
    {
        check(aliro::getCertificatePublicKey(identity.certificate) == readerPublicKey,
              "The certificate isn't the one of the key of the Aliro reader.");
        certificate =
            aliro::compressCertificate(identity.certificate, identity.issuerPublicKey);
    }

    aliro::Transaction transaction;
    transaction.groupPublicKey = !identity.groupPublicKey.empty() ? identity.groupPublicKey
                                 : certificate.empty()            ? readerPublicKey
                                                                  : identity.issuerPublicKey;
    aliro::getX(transaction.groupPublicKey);
    transaction.readerIdentifier = identity.groupIdentifier;
    append(transaction.readerIdentifier, identity.groupSubIdentifier);
    transaction.identifier             = createTransactionIdentifier();
    transaction.proprietaryInformation = session_->application.proprietaryInformation;
    auto ephemeral                     = createEphemeralKeys();
    security::SecureZeroGuard guard{&ephemeral.privateKey};
    transaction.readerEphemeralKey = ephemeral.publicKey;

    const bool fast = options.allowFast &&
                      std::any_of(options.knownCredentials.begin(),
                                  options.knownCredentials.end(),
                                  [](const AliroKnownCredential &credential) {
                                      return !credential.persistentKey.empty();
                                  });
    transaction.flags = {static_cast<unsigned char>(fast ? 0x01 : 0x00),
                         static_cast<unsigned char>(options.userAuthentication)};

    AliroCredential credential;
    run([&]() {
        ByteVector cryptogram;
        sendAuth0(transaction, fast, cryptogram);
        if (!fast || !authenticateFast(transaction, cryptogram, options, credential))
            authenticateStandard(transaction, ephemeral.privateKey, certificate, privateKey,
                                 options, credential);
        session_->signaling     = credential.signaling;
        session_->authenticated = true;
    });
    return credential;
}

void AliroISO7816Commands::sendAuth0(aliro::Transaction &transaction, bool fast,
                                     ByteVector &cryptogram)
{
    ByteVector data;
    append(data, aliro::encodeTLV(0x41, {transaction.flags[0]}));
    append(data, aliro::encodeTLV(0x42, {transaction.flags[1]}));
    append(data, aliro::encodeTLV(0x5C, {VERSION_1_0 >> 8, VERSION_1_0 & 0xFF}));
    append(data, aliro::encodeTLV(0x87, transaction.readerEphemeralKey));
    append(data, aliro::encodeTLV(0x4C, transaction.identifier));
    append(data, aliro::encodeTLV(0x4D, transaction.readerIdentifier));

    const auto answer              = aliro::parseTLV(transmit(CLA_ALIRO, INS_AUTH0, data));
    transaction.deviceEphemeralKey = getValue(answer, 0x86, aliro::PUBLIC_KEY_SIZE);
    aliro::getX(transaction.deviceEphemeralKey);
    if (const auto extension = aliro::findTLV(answer, 0xB2))
        transaction.responseExtension = extension->encoded;
    if (fast)
        cryptogram = getValue(answer, 0x9D, CRYPTOGRAM_SIZE);
    else
        check(!aliro::findTLV(answer, 0x9D), "Unexpected answer of the Aliro phone.");
}

void AliroISO7816Commands::readStatus(const std::vector<aliro::TLVData> &data,
                                      AliroCredential &credential)
{
    credential.signaling = static_cast<unsigned short>(readUint16(getValue(data, 0x5E, 2), 0));
    credential.accessDocumentDate     = readDate(data, 0x91);
    credential.revocationDocumentDate = readDate(data, 0x92);
}

bool AliroISO7816Commands::authenticateFast(const aliro::Transaction &transaction,
                                            const ByteVector &cryptogram,
                                            const AliroAuthenticationOptions &options,
                                            AliroCredential &credential)
{
    for (const auto &known : options.knownCredentials)
    {
        if (known.persistentKey.empty())
            continue;
        auto keys = transaction.deriveFastKeys(known.persistentKey, known.publicKey);
        auto key  = aliro::getDerivedKey(keys, 0);
        security::SecureZeroGuard guard{&keys, &key};
        ByteVector plain;
        if (!aliro::decryptGCM(key, ByteVector(12, 0x00), cryptogram, plain))
            continue;

        session_->channel = std::make_unique<aliro::SecureChannel>(
            aliro::getDerivedKey(keys, 1), aliro::getDerivedKey(keys, 2));
        readStatus(aliro::parseTLV(plain), credential);
        credential.fast          = true;
        credential.publicKey     = known.publicKey;
        credential.persistentKey = known.persistentKey;
        return true;
    }
    return false;
}

void AliroISO7816Commands::authenticateStandard(const aliro::Transaction &transaction,
                                                const ByteVector &ephemeralPrivateKey,
                                                const ByteVector &certificate,
                                                const std::shared_ptr<P256Key> &privateKey,
                                                const AliroAuthenticationOptions &options,
                                                AliroCredential &credential)
{
    if (!certificate.empty())
        transmit(CLA_ALIRO, INS_LOAD_CERT, certificate);

    ByteVector data = aliro::encodeTLV(
        0x41, {static_cast<unsigned char>(options.useKeySlot ? 0x00 : 0x01)});
    append(data, aliro::encodeTLV(
                     0x9E, ECDSACryptoService().sign(transaction.getReaderSignedData(), privateKey)));
    const auto encrypted = transmit(CLA_ALIRO, INS_AUTH1, data);

    auto sharedKey =
        transaction.deriveSharedKey(ephemeralPrivateKey, transaction.deviceEphemeralKey);
    auto keys = transaction.deriveStandardKeys(sharedKey);
    security::SecureZeroGuard guard{&sharedKey, &keys};
    session_->channel = std::make_unique<aliro::SecureChannel>(aliro::getDerivedKey(keys, 0),
                                                               aliro::getDerivedKey(keys, 1));
    const auto answer = aliro::parseTLV(session_->channel->decryptResponse(encrypted));

    if (options.useKeySlot)
    {
        session_->error   = AliroReaderStatus::NO_KEY_SLOT;
        const auto &slot  = getValue(answer, 0x4E, 8);
        session_->error   = AliroReaderStatus::PUBLIC_KEY_NOT_FOUND;
        for (const auto &known : options.knownCredentials)
        {
            if (aliro::getKeySlot(known.publicKey) != slot)
                continue;
            credential.publicKey = known.publicKey;
            // Another key might have the same short identifier.
            if (aliro::verify(known.publicKey, transaction.getDeviceSignedData(),
                              getValue(answer, 0x9E, SIGNATURE_SIZE)))
                break;
        }
        check(!credential.publicKey.empty(), "The Aliro credential isn't a known one.");
    }
    else
    {
        session_->error      = AliroReaderStatus::NO_PUBLIC_KEY;
        credential.publicKey = getValue(answer, 0x5A, aliro::PUBLIC_KEY_SIZE);
    }

    session_->error       = AliroReaderStatus::NO_SIGNATURE;
    const auto &signature = getValue(answer, 0x9E, SIGNATURE_SIZE);
    session_->error       = AliroReaderStatus::INVALID_SIGNATURE;
    check(aliro::verify(credential.publicKey, transaction.getDeviceSignedData(), signature),
          "The signature of the Aliro credential is wrong.");

    session_->error = AliroReaderStatus::INVALID_DATA_FORMAT;
    readStatus(answer, credential);
    if (const auto subset = aliro::findTLV(answer, 0x4B))
        credential.mailboxSubset = subset->value;
    credential.persistentKey =
        transaction.derivePersistentKey(sharedKey, credential.publicKey);
    session_->stepUpKey = aliro::getDerivedKey(keys, 2);
}

void AliroISO7816Commands::checkMailbox(unsigned short right) const
{
    check(session_ && session_->authenticated && !session_->stepUp,
          "The Aliro mailbox is only available between the authentication and the documents.");
    check((session_->signaling & right) != 0,
          "The Aliro credential doesn't allow this access to its mailbox.");
}

ByteVector AliroISO7816Commands::readMailbox(unsigned short offset, unsigned short length)
{
    checkMailbox(ALIRO_MAILBOX_READABLE);
    ByteVector range;
    addUint16(range, offset);
    addUint16(range, length);
    ByteVector request = aliro::encodeTLV(0x8C, {0x00});
    append(request, aliro::encodeTLV(0x87, range));

    ByteVector result;
    run([&]() {
        result = exchange(aliro::encodeTLV(0xBA, request));
        check(result.size() == length, "Unexpected answer of the Aliro phone.");
    });
    return result;
}

void AliroISO7816Commands::writeMailbox(unsigned short offset, const ByteVector &data)
{
    checkMailbox(ALIRO_MAILBOX_WRITABLE);
    check(!data.empty() && data.size() <= MAILBOX_WRITE_SIZE,
          "From 1 to 1024 bytes can be written at once in an Aliro mailbox.");
    ByteVector content;
    addUint16(content, offset);
    append(content, data);
    ByteVector request = aliro::encodeTLV(0x8C, {0x00});
    append(request, aliro::encodeTLV(0x8A, content));
    run([&]() { exchange(aliro::encodeTLV(0xBA, request)); });
}

void AliroISO7816Commands::startStepUp()
{
    if (session_->stepUp)
        return;
    if (session_->signaling & ALIRO_STEP_UP_NEEDS_SELECTION)
        transmit(CLA_ISO, INS_SELECT, STEP_UP_AID);
    session_->channel = std::make_unique<aliro::SecureChannel>(
        aliro::deriveStepUpKey(session_->stepUpKey, true),
        aliro::deriveStepUpKey(session_->stepUpKey, false));
    session_->stepUp = true;
}

std::vector<AliroDocument>
AliroISO7816Commands::requestDocuments(const std::string &type,
                                       const std::vector<std::string> &elements)
{
    check(type == ALIRO_ACCESS_DOCUMENT || type == ALIRO_REVOCATION_DOCUMENT,
          "Unknown type of Aliro document.");
    check(!elements.empty(), "Tell which elements of the Aliro document are requested.");
    check(session_ && session_->authenticated && !session_->stepUpKey.empty(),
          "The Aliro documents need a standard authentication.");
    const auto available = type == ALIRO_ACCESS_DOCUMENT ? ALIRO_HAS_ACCESS_DOCUMENT
                                                         : ALIRO_HAS_REVOCATION_DOCUMENT;
    check((session_->signaling & available) != 0,
          "The Aliro credential doesn't have this document.");

    const auto text = &CborValue::encodeText;
    std::vector<std::pair<ByteVector, ByteVector>> names;
    for (const auto &element : elements)
        names.emplace_back(text(element), CborValue::encodeBoolean(false));
    const auto items = CborValue::encodeMap(
        {{text("1"), CborValue::encodeMap({{text(type), CborValue::encodeMap(names)}})},
         {text("5"), text(type)}});
    const auto request = CborValue::encodeMap(
        {{text("1"), text("1.0")},
         {text("2"), CborValue::encodeArray({CborValue::encodeMap(
                         {{text("1"),
                           CborValue::encodeTag(24, CborValue::encodeBytes(items))}})})}});
    check(request.size() + 64 <= MAX_DATA, "Too many elements of the Aliro document.");

    std::vector<AliroDocument> documents;
    run([&]() {
        startStepUp();
        const auto message = CborValue::encodeMap(
            {{text("data"),
              CborValue::encodeBytes(session_->channel->encryptCommand(request))}});
        const auto answer =
            aliro::parseTLV(transmit(CLA_ISO, INS_ENVELOPE, aliro::encodeTLV(0x53, message)));
        const auto content = aliro::findTLV(answer, 0x53);
        check(content != nullptr, "Unexpected answer of the Aliro phone.");
        const auto response = CborValue::decode(content->value);
        documents           = AliroDocument::fromResponse(
            session_->channel->decryptResponse(response.get("data").getBytes()));
        check(std::all_of(documents.begin(), documents.end(),
                          [&type](const AliroDocument &document) {
                              return document.getType() == type;
                          }),
              "The phone gave another Aliro document.");
    });
    return documents;
}

void AliroISO7816Commands::finish(AliroReaderStatus status)
{
    check(session_ && session_->authenticated, "There is no Aliro transaction to finish.");
    ByteVector data;
    addUint16(data, static_cast<unsigned short>(status));
    run([&]() { exchange(aliro::encodeTLV(0x97, data)); });
    session_.reset();
}
}

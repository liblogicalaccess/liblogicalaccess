/**
 * \file globalplatformiso7816commands.cpp
 * \brief GlobalPlatform ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/globalplatformiso7816commands.hpp>

#include <logicalaccess/bertlv.hpp>
#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/cards/p256key.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformdata.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformoperations.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformsecurechannel.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunit.hpp>
#include <logicalaccess/services/ecdsa_crypto_service.hpp>

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace logicalaccess
{
using namespace globalplatform;

namespace
{
constexpr unsigned char CLA_ISO = 0x00;
constexpr unsigned char CLA_GP  = 0x80;

constexpr unsigned char INS_INITIALIZE_UPDATE = 0x50;
constexpr unsigned char INS_SELECT            = 0xA4;
constexpr unsigned char INS_GET_RESPONSE      = 0xC0;
constexpr unsigned char INS_GET_DATA          = 0xCA;
constexpr unsigned char INS_PUT_KEY           = 0xD8;
constexpr unsigned char INS_STORE_DATA        = 0xE2;
constexpr unsigned char INS_DELETE            = 0xE4;
constexpr unsigned char INS_INSTALL           = 0xE6;
constexpr unsigned char INS_LOAD              = 0xE8;
constexpr unsigned char INS_SET_STATUS        = 0xF0;
constexpr unsigned char INS_GET_STATUS        = 0xF2;

constexpr unsigned char LAST_BLOCK = 0x80;
constexpr size_t MAX_BLOCKS        = 256;

constexpr unsigned short SW_OK             = 0x9000;
constexpr unsigned short SW_MORE_DATA      = 0x6310;
constexpr unsigned short SW_CARD_LOCKED    = 0x6283;
constexpr unsigned short SW_WRONG_LENGTH   = 0x6700;
constexpr unsigned short SW_SECURITY       = 0x6982;
constexpr unsigned short SW_WRONG_MAC      = 0x6988;
constexpr unsigned short SW_WRONG_DATA     = 0x6A80;
constexpr unsigned short SW_NOT_SUPPORTED  = 0x6A81;
constexpr unsigned short SW_WRONG_P1P2     = 0x6A86;
constexpr unsigned short SW_DATA_NOT_FOUND = 0x6A88;

constexpr unsigned short TAG_AID             = 0x4F;
constexpr unsigned short TAG_CARD_DATA       = 0x66;
constexpr unsigned short TAG_FCI             = 0x6F;
constexpr unsigned short TAG_SELECTED_AID    = 0x84;
constexpr unsigned short TAG_LOAD_FILE       = 0xC4;
constexpr unsigned short TAG_PRODUCTION_DATA = 0x9F7F;

constexpr size_t PRODUCTION_DATA_SIZE = 42;
constexpr size_t SERIAL_NUMBER_OFFSET = 12;
constexpr size_t SERIAL_NUMBER_SIZE   = 4;

constexpr size_t KCV_SIZE = 3;

constexpr unsigned char KEY_TYPE_3DES       = 0x80;
constexpr unsigned char KEY_TYPE_AES        = 0x88;
constexpr unsigned char KEY_TYPE_EC_PUBLIC  = 0xB0;
constexpr unsigned char KEY_TYPE_EC_CURVE   = 0xF0;
constexpr unsigned char CURVE_P256          = 0x00;
constexpr unsigned char VERSION_TOKEN_KEY   = 0x70;
constexpr unsigned char VERSION_RECEIPT_KEY = 0x71;

// The package of the security domains, that the cards have from the start.
const ByteVector DOMAIN_PACKAGE = {0xA0, 0x00, 0x00, 0x01, 0x51, 0x53, 0x50};
const ByteVector DOMAIN_APPLET  = {0xA0, 0x00, 0x00, 0x01, 0x51, 0x53, 0x50, 0x41};

/// The commands that the cards can receive in several parts.
bool canBeSplit(unsigned char instruction)
{
    return instruction == INS_INSTALL || instruction == INS_DELETE ||
           instruction == INS_PUT_KEY;
}

void check(bool condition, const std::string &message)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException, message);
}

void append(ByteVector &data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
}

std::string explain(unsigned short status)
{
    switch (status)
    {
    case 0x6283: return "the card is locked";
    case 0x6581: return "memory failure";
    case 0x6982: return "security conditions not satisfied";
    case 0x6983: return "the keys are blocked";
    case 0x6985: return "conditions of use not satisfied";
    case 0x6988: return "wrong MAC";
    case 0x6A80: return "wrong data";
    case 0x6A81: return "function not supported";
    case 0x6A82: return "not found";
    case 0x6A84: return "not enough memory";
    case 0x6A86: return "wrong parameters";
    case 0x6A88: return "data not found";
    case 0x6D00: return "unknown command";
    case 0x6E00: return "unknown class of command";
    default: return "";
    }
}

[[noreturn]] void throwRefused(const std::string &action, unsigned short status)
{
    std::ostringstream message;
    message << "The card refused to " << action << ": status " << std::hex
            << std::uppercase << std::setfill('0') << std::setw(4) << status;
    const auto explanation = explain(status);
    if (!explanation.empty())
        message << " (" << explanation << ")";
    THROW_EXCEPTION_WITH_LOG(CardException, message.str());
}

/// Some cards answer without the tag.
ByteVector getContent(const ByteVector &data, unsigned short tag)
{
    try
    {
        const auto list = bertlv::parseTLV(data);
        const auto item = bertlv::findTLV(list, tag);
        if (item)
            return item->value;
    }
    catch (const LibLogicalAccessException &)
    {
        LOG(LogLevel::DEBUGS) << "The card gave data without their tag.";
    }
    return data;
}

/// The first bytes of the encryption of a constant block, to check a key without giving
/// it.
ByteVector getCheckValue(const ByteVector &key, bool isAES)
{
    auto encrypted =
        isAES ? AESHelper::AESEncrypt(ByteVector(16, 0x01), key, ByteVector(16))
              : DESHelper::DESEncrypt(ByteVector(8, 0x00), key, ByteVector(8));
    encrypted.resize(KCV_SIZE);
    return encrypted;
}
}

GlobalPlatformISO7816Commands::GlobalPlatformISO7816Commands()
    : GlobalPlatformISO7816Commands(CMD_GLOBALPLATFORMISO7816)
{
}

GlobalPlatformISO7816Commands::GlobalPlatformISO7816Commands(std::string ct)
    : GlobalPlatformCommands(ct)
{
}

GlobalPlatformISO7816Commands::~GlobalPlatformISO7816Commands() = default;

ByteVector GlobalPlatformISO7816Commands::createChallenge(size_t size) const
{
    return RandomHelper::bytes(size);
}

std::shared_ptr<void> GlobalPlatformISO7816Commands::lockCard() const
{
    const auto adapter   = getReaderCardAdapter();
    const auto transport = adapter ? adapter->getDataTransport() : nullptr;
    const auto unit      = std::dynamic_pointer_cast<ISO7816ReaderUnit>(
        transport ? transport->getReaderUnit() : nullptr);
    return unit ? unit->lockCard() : nullptr;
}

GlobalPlatformISO7816Commands::Answer
GlobalPlatformISO7816Commands::send(const ByteVector &apdu) const
{
    const auto adapter =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    check(adapter != nullptr, "The GlobalPlatform commands need an ISO7816 reader.");

    auto response = adapter->sendAPDUCommand(apdu);
    Answer answer;
    answer.data = response.getData();
    while (response.getSW1() == 0x61)
    {
        response = adapter->sendAPDUCommand(CLA_ISO, INS_GET_RESPONSE, 0x00, 0x00,
                                            response.getSW2());
        EXCEPTION_ASSERT_WITH_LOG(
            response.getSW1() != 0x61 ||
                (!response.getData().empty() && answer.data.size() <= 0xFFFF),
            CardException, "Cannot get the answer of the card.");
        append(answer.data, response.getData());
    }
    answer.status =
        static_cast<unsigned short>(response.getSW1() << 8 | response.getSW2());
    return answer;
}

GlobalPlatformISO7816Commands::Answer
GlobalPlatformISO7816Commands::transmit(const ByteVector &command, bool hasAnswer)
{
    const size_t dataSize = command.size() - 4;
    // Checked first: such an error of the application must not close the channel.
    size_t maxSize      = channel_ ? channel_->getMaxDataSize() : 0xFF;
    const bool canSplit = channel_ && canBeSplit(command[1]);
    if (canSplit)
        maxSize = (std::max)(maxSize, channel_->getMaxSplitDataSize());
    check(dataSize <= maxSize, "Too much data for a GlobalPlatform command.");

    if (!channel_)
    {
        ByteVector apdu(command.begin(), command.begin() + 4);
        if (dataSize > 0)
            apdu.push_back(static_cast<unsigned char>(dataSize));
        apdu.insert(apdu.end(), command.begin() + 4, command.end());
        if (hasAnswer)
            apdu.push_back(0x00);
        return send(apdu);
    }

    try
    {
        const auto parts = channel_->wrap(command, hasAnswer, canSplit);
        for (size_t i = 0; i + 1 < parts.size(); ++i)
        {
            auto refusal = send(parts[i]);
            if (refusal.status == SW_OK)
                continue;
            // The card didn't receive the MAC: the channel can't be used anymore.
            closeSecureChannel();
            refusal.data.clear();
            return refusal;
        }
        auto answer = send(parts.back());
        answer.data = channel_->unwrap(answer.data, answer.status);
        // The card has closed the channel.
        if (answer.status == SW_SECURITY || answer.status == SW_WRONG_MAC)
            closeSecureChannel();
        return answer;
    }
    catch (...)
    {
        closeSecureChannel();
        throw;
    }
}

ByteVector GlobalPlatformISO7816Commands::execute(const std::string &action,
                                                  const ByteVector &command,
                                                  bool hasAnswer)
{
    auto answer = transmit(command, hasAnswer);
    if (answer.status != SW_OK)
        throwRefused(action, answer.status);
    return std::move(answer.data);
}

void GlobalPlatformISO7816Commands::selectSecurityDomain(const ByteVector &aid)
{
    closeSecureChannel();
    securityDomain_.clear();

    ByteVector command = {CLA_ISO, INS_SELECT, 0x04, 0x00};
    append(command, aid);
    const auto answer = transmit(command);
    if (answer.status == SW_CARD_LOCKED)
        LOG(LogLevel::WARNINGS)
            << "The card is locked: only its security domain can be used.";
    else if (answer.status != SW_OK)
        throwRefused("select the security domain", answer.status);

    securityDomain_ = aid;
    if (aid.empty())
    {
        const auto content = getContent(answer.data, TAG_FCI);
        const auto domain  = getContent(content, TAG_SELECTED_AID);
        // The same data are returned if there is no AID in them.
        if (domain != content)
            securityDomain_ = domain;
    }
}

ByteVector GlobalPlatformISO7816Commands::getData(unsigned short tag)
{
    const auto answer =
        transmit({CLA_GP, INS_GET_DATA, static_cast<unsigned char>(tag >> 8),
                  static_cast<unsigned char>(tag)});
    return answer.status == SW_OK ? answer.data : ByteVector();
}

GlobalPlatformCardInfo GlobalPlatformISO7816Commands::getCardInformation()
{
    GlobalPlatformCardInfo info;
    info.securityDomain = securityDomain_;

    const auto cardData = getData(TAG_CARD_DATA);
    if (!cardData.empty())
        readCardData(cardData, info);
    info.issuerIdentificationNumber = getContent(getData(0x42), 0x42);
    info.cardImageNumber            = getContent(getData(0x45), 0x45);

    const auto productionData =
        getContent(getData(TAG_PRODUCTION_DATA), TAG_PRODUCTION_DATA);
    if (productionData.size() == PRODUCTION_DATA_SIZE)
    {
        info.productionData = productionData;
        const auto serial   = productionData.begin() + SERIAL_NUMBER_OFFSET;
        info.chipSerialNumber.assign(serial, serial + SERIAL_NUMBER_SIZE);
    }
    return info;
}

std::vector<GlobalPlatformKeyInfo> GlobalPlatformISO7816Commands::getKeyInformation()
{
    return readKeyInformation(
        execute("give the information of its keys", {CLA_GP, INS_GET_DATA, 0x00, 0xE0}));
}

std::shared_ptr<GlobalPlatformKey>
GlobalPlatformISO7816Commands::prepareKey(const std::shared_ptr<GlobalPlatformKey> &key,
                                          unsigned char number) const
{
    check(key && key->getKeyStorage(), "A management key is missing.");
    const auto chip = getChip();
    const auto bound =
        bindKeyStorage(key, chip ? chip->getKeyStorageContextProvider() : nullptr);
    if (!bound->getKeyDiversification())
        return bound;

    ByteVector diversification;
    bound->getKeyDiversification()->initDiversification(diversificationData_, 0, bound,
                                                        number, diversification);
    check(!diversification.empty(),
          "The diversification of a management key has no input.");
    auto derived = std::make_shared<GlobalPlatformKey>(*bound);
    bound->getKeyStorage()->diversifyKey(derived, diversification);
    return derived;
}

GlobalPlatformKeySet
GlobalPlatformISO7816Commands::prepareKeys(const GlobalPlatformKeySet &keys) const
{
    GlobalPlatformKeySet result;
    result.enc     = prepareKey(keys.enc, 1);
    result.mac     = prepareKey(keys.mac, 2);
    result.dek     = prepareKey(keys.dek, 3);
    result.version = keys.version;
    return result;
}

void GlobalPlatformISO7816Commands::openSecureChannel(
    const GlobalPlatformKeySet &keys, const GlobalPlatformChannelOptions &options)
{
    closeSecureChannel();
    check(keys.enc && keys.mac && keys.dek, "A management key is missing.");
    lock_ = lockCard();
    try
    {
        // Asked before, as another command would cancel the authentication.
        GlobalPlatformCardInfo info;
        const auto cardData = getData(TAG_CARD_DATA);
        if (!cardData.empty())
            readCardData(cardData, info);

        ByteVector challenge;
        const auto initialize = [&](size_t challengeSize)
        {
            challenge          = createChallenge(challengeSize);
            ByteVector command = {CLA_GP, INS_INITIALIZE_UPDATE, keys.version, 0x00};
            append(command, challenge);
            return transmit(command);
        };
        const bool isAES = keys.enc->isAES();
        const auto size  = isAES ? ChannelStart::getHostChallengeSize(info.protocols) : 8;
        auto initialization = initialize(size);
        // The card uses MACs of 16 bytes without saying it. It didn't use its keys yet.
        if (initialization.status == SW_WRONG_LENGTH && isAES && size == 8)
            initialization = initialize(16);
        if (initialization.status != SW_OK)
            throwRefused("open a secure channel", initialization.status);
        const ChannelStart start(initialization.data, info.protocols);
        diversificationData_ = start.diversificationData;

        // Throws if the card has other keys. Nothing more is sent to it.
        auto channel      = SecureChannel::create(start, challenge, prepareKeys(keys));
        const auto answer = send(channel->authenticate(options));
        if (answer.status != SW_OK)
            throwRefused("authenticate this program", answer.status);
        channel_ = std::move(channel);
    }
    catch (...)
    {
        closeSecureChannel();
        throw;
    }
}

void GlobalPlatformISO7816Commands::closeSecureChannel()
{
    channel_.reset();
    lock_.reset();
    diversificationData_.clear();
}

bool GlobalPlatformISO7816Commands::isSecureChannelOpen() const
{
    return channel_ != nullptr;
}

void GlobalPlatformISO7816Commands::requireSecureChannel() const
{
    check(channel_ != nullptr, "This command needs a secure channel.");
}

std::vector<GlobalPlatformEntry>
GlobalPlatformISO7816Commands::getStatus(unsigned char type, bool isOptional)
{
    requireSecureChannel();
    std::vector<GlobalPlatformEntry> entries;
    unsigned char part = 0x02; // First part, in TLV format
    for (;;)
    {
        const auto answer = transmit({CLA_GP, INS_GET_STATUS, type, part, TAG_AID, 0x00});
        if (answer.status == SW_DATA_NOT_FOUND)
            return entries;
        if (isOptional &&
            (answer.status == SW_WRONG_P1P2 || answer.status == SW_WRONG_DATA ||
             answer.status == SW_NOT_SUPPORTED))
            return entries;
        if (answer.status != SW_OK && answer.status != SW_MORE_DATA)
            throwRefused("list its content", answer.status);

        const auto count = entries.size();
        readEntries(answer.data, entries);
        if (answer.status == SW_OK)
            return entries;
        EXCEPTION_ASSERT_WITH_LOG(entries.size() > count, CardException,
                                  "The card doesn't finish the list of its content.");
        part = 0x03; // Next part
    }
}

GlobalPlatformEntry GlobalPlatformISO7816Commands::getMainSecurityDomain()
{
    const auto entries = getStatus(0x80);
    EXCEPTION_ASSERT_WITH_LOG(!entries.empty(), CardException,
                              "The card didn't give its main security domain.");
    return entries.front();
}

std::vector<GlobalPlatformEntry> GlobalPlatformISO7816Commands::getApplets()
{
    return getStatus(0x40);
}

std::vector<GlobalPlatformEntry> GlobalPlatformISO7816Commands::getPackages()
{
    // With the applets that they contain, if the card can do it.
    const auto entries = getStatus(0x10, true);
    return entries.empty() ? getStatus(0x20) : entries;
}

GlobalPlatformReceipt
GlobalPlatformISO7816Commands::loadPackage(const CapFile &package,
                                           const GlobalPlatformLoadOptions &options)
{
    requireSecureChannel();
    const auto data        = bertlv::encodeTLV(TAG_LOAD_FILE, package.getLoadData());
    const size_t blockSize = channel_->getMaxDataSize();
    const size_t count     = (data.size() + blockSize - 1) / blockSize;
    check(count <= MAX_BLOCKS, "The package is too large to be loaded in a card.");

    const auto &token = options.token.value;
    auto command      = getLoadCommand(package, options, !token.empty());
    appendToken(command, token);
    auto answer = execute("load the package", command);

    for (size_t i = 0; i < count; ++i)
    {
        const auto begin = data.begin() + i * blockSize;
        const auto size  = (std::min)(blockSize, data.size() - i * blockSize);
        command = {CLA_GP, INS_LOAD,
                   static_cast<unsigned char>(i + 1 == count ? LAST_BLOCK : 0x00),
                   static_cast<unsigned char>(i)};
        command.insert(command.end(), begin, begin + size);
        answer = execute("load the package", command);
    }
    return readReceipt(answer, {package.getAID(), options.securityDomain.empty()
                                                      ? securityDomain_
                                                      : options.securityDomain});
}

GlobalPlatformReceipt
GlobalPlatformISO7816Commands::installApplet(const ByteVector &package,
                                             const ByteVector &applet,
                                             const GlobalPlatformInstallOptions &options)
{
    requireSecureChannel();
    const auto &token = options.token.value;
    auto command      = getInstallCommand(package, applet, options, !token.empty());
    appendToken(command, token);
    return readReceipt(execute("install the applet", command),
                       {package, options.instance.empty() ? applet : options.instance});
}

GlobalPlatformReceipt
GlobalPlatformISO7816Commands::remove(const ByteVector &aid, bool withApplets,
                                      const GlobalPlatformToken &token)
{
    requireSecureChannel();
    auto command = getRemoveCommand(aid, withApplets, token, !token.value.empty());
    appendToken(command, token.value);
    return readReceipt(execute("delete the applet or package", command), {aid});
}

GlobalPlatformReceipt GlobalPlatformISO7816Commands::createSecurityDomain(
    const ByteVector &aid, const GlobalPlatformInstallOptions &options)
{
    auto domain     = options;
    domain.instance = aid;
    domain.privileges |= GP_PRIVILEGE_SECURITY_DOMAIN;
    // Otherwise, the usual AID of the applet would be used.
    check(!aid.empty(), "The AID of the security domain is needed.");
    return installApplet(DOMAIN_PACKAGE, DOMAIN_APPLET, domain);
}

GlobalPlatformReceipt
GlobalPlatformISO7816Commands::changeSecurityDomain(const ByteVector &aid,
                                                    const ByteVector &securityDomain,
                                                    const GlobalPlatformToken &token)
{
    requireSecureChannel();
    auto command =
        getChangeDomainCommand(aid, securityDomain, token, !token.value.empty());
    appendToken(command, token.value);
    return readReceipt(execute("change the security domain", command),
                       {securityDomain_, aid, securityDomain});
}

void GlobalPlatformISO7816Commands::setLocked(const ByteVector &aid, bool isLocked)
{
    requireSecureChannel();
    // Not appendAID(): there is no length. It must be a whole AID.
    ByteVector checkedAid;
    appendAID(checkedAid, aid);
    ByteVector command = {CLA_GP, INS_SET_STATUS, 0x40,
                          static_cast<unsigned char>(isLocked ? 0x80 : 0x00)};
    append(command, aid);
    execute(isLocked ? "lock the applet" : "unlock the applet", command, false);
}

void GlobalPlatformISO7816Commands::personalize(const ByteVector &applet,
                                                const std::vector<ByteVector> &blocks,
                                                GlobalPlatformDataFormat format,
                                                bool areEncrypted)
{
    requireSecureChannel();
    const size_t maxSize = channel_->getMaxDataSize();
    check(!blocks.empty() && blocks.size() <= MAX_BLOCKS,
          "The personalization needs 1 to 256 blocks of data.");
    check(std::all_of(blocks.begin(), blocks.end(), [maxSize](const ByteVector &block)
                      { return !block.empty() && block.size() <= maxSize; }),
          "A block of personalization data is empty or too long.");

    if (!applet.empty())
    {
        ByteVector command = {CLA_GP, INS_INSTALL, 0x20, 0x00, 0x00, 0x00};
        appendAID(command, applet);
        command.insert(command.end(), 3, 0x00); // No privilege, parameter or token
        execute("personalize the applet", command);
    }

    auto options = static_cast<unsigned char>(format);
    if (areEncrypted)
        options |= 0x60;
    for (size_t i = 0; i < blocks.size(); ++i)
    {
        ByteVector command = {CLA_GP, INS_STORE_DATA,
                              static_cast<unsigned char>(i + 1 == blocks.size()
                                                             ? options | LAST_BLOCK
                                                             : options),
                              static_cast<unsigned char>(i)};
        append(command, blocks[i]);
        execute("store the personalization data", command, false);
    }
}

ByteVector GlobalPlatformISO7816Commands::encryptSecret(const ByteVector &data)
{
    requireSecureChannel();
    check(!data.empty(), "There is nothing to encrypt.");
    return channel_->encryptSecret(data);
}

void GlobalPlatformISO7816Commands::putKeys(const GlobalPlatformKeySet &keys,
                                            unsigned char replacedVersion)
{
    requireSecureChannel();
    check(keys.version >= 0x01 && keys.version <= 0x7F && replacedVersion <= 0x7F,
          "The version of management keys is 1 to 127.");
    const auto newKeys = prepareKeys(keys);
    check(newKeys.mac->getKeyType() == newKeys.enc->getKeyType() &&
              newKeys.dek->getKeyType() == newKeys.enc->getKeyType(),
          "The management keys must have the same type.");

    // Three keys, from the first one.
    ByteVector command      = {CLA_GP, INS_PUT_KEY, replacedVersion, 0x81, keys.version};
    ByteVector confirmation = {keys.version};
    for (const auto &key : {newKeys.enc, newKeys.mac, newKeys.dek})
        appendSecretKey(command, confirmation, key);
    putKey(command, confirmation);
}

void GlobalPlatformISO7816Commands::appendSecretKey(
    ByteVector &command, ByteVector &confirmation,
    const std::shared_ptr<GlobalPlatformKey> &key) const
{
    auto value = key->getKeyStorage()->exportKeyData(key);
    security::SecureZeroGuard valueGuard{&value};
    check(value.size() == key->getLength(), "A new key for the card has no value.");
    const bool isAES      = key->isAES();
    const auto checkValue = getCheckValue(value, isAES);

    // The keys of 24 bytes are completed to have whole blocks.
    const size_t blockSize = channel_->getSecretBlockSize();
    auto padded            = value;
    security::SecureZeroGuard paddedGuard{&padded};
    if (padded.size() % blockSize != 0)
    {
        ByteVector completed((value.size() / blockSize + 1) * blockSize, 0x00);
        std::copy(value.begin(), value.end(), completed.begin());
        padded.swap(completed);
        security::secureZeroBuffer(completed);
    }
    const auto encrypted = channel_->encryptSecret(padded);

    command.push_back(isAES ? KEY_TYPE_AES : KEY_TYPE_3DES);
    if (isAES)
    {
        command.push_back(static_cast<unsigned char>(encrypted.size() + 1));
        command.push_back(static_cast<unsigned char>(value.size()));
    }
    else
        command.push_back(static_cast<unsigned char>(encrypted.size()));
    append(command, encrypted);
    command.push_back(static_cast<unsigned char>(checkValue.size()));
    append(command, checkValue);
    append(confirmation, checkValue);
}

void GlobalPlatformISO7816Commands::putKey(const ByteVector &command,
                                           const ByteVector &confirmation)
{
    const auto answer = execute("write the keys", command);
    EXCEPTION_ASSERT_WITH_LOG(answer == confirmation, CardException,
                              "The card accepted the keys, but it didn't confirm them as "
                              "expected. Check them before the old ones are lost.");
}

void GlobalPlatformISO7816Commands::putTokenKey(const std::shared_ptr<Key> &key,
                                                bool isReplaced)
{
    requireSecureChannel();
    const unsigned char replaced = isReplaced ? VERSION_TOKEN_KEY : 0x00;
    ByteVector command      = {CLA_GP, INS_PUT_KEY, replaced, 0x01, VERSION_TOKEN_KEY};
    ByteVector confirmation = {VERSION_TOKEN_KEY};
    if (const auto privateKey = std::dynamic_pointer_cast<P256Key>(key))
    {
        const auto chip      = getChip();
        const auto publicKey = ECDSACryptoService().getPublicKey(bindKeyStorage(
            privateKey, chip ? chip->getKeyStorageContextProvider() : nullptr));
        command.push_back(KEY_TYPE_EC_PUBLIC);
        appendWithLength(command, publicKey);
        // The curve, then no check value.
        append(command, {KEY_TYPE_EC_CURVE, 0x01, CURVE_P256, 0x00});
    }
    else
    {
        const auto symmetricKey = std::dynamic_pointer_cast<GlobalPlatformKey>(key);
        check(symmetricKey && symmetricKey->isAES(),
              "The tokens need a P-256 key or an AES key.");
        appendSecretKey(command, confirmation, prepareKey(symmetricKey, 1));
    }
    putKey(command, confirmation);
}

void GlobalPlatformISO7816Commands::putReceiptKey(
    const std::shared_ptr<GlobalPlatformKey> &key, bool isReplaced)
{
    requireSecureChannel();
    check(key && key->isAES(), "The receipts need an AES key.");
    const unsigned char replaced = isReplaced ? VERSION_RECEIPT_KEY : 0x00;
    ByteVector command      = {CLA_GP, INS_PUT_KEY, replaced, 0x01, VERSION_RECEIPT_KEY};
    ByteVector confirmation = {VERSION_RECEIPT_KEY};
    appendSecretKey(command, confirmation, prepareKey(key, 1));
    putKey(command, confirmation);
}

JCOPISO7816Commands::JCOPISO7816Commands()
    : GlobalPlatformISO7816Commands(CMD_JCOPISO7816)
{
}

JCOPIdentification JCOPISO7816Commands::identify()
{
    check(!isSecureChannelOpen(),
          "The secure channel must be closed to identify the card.");
    selectSecurityDomain();
    auto answer = transmit({CLA_GP, INS_GET_DATA, 0x00, 0xFE, 0xDF, 0x28});
    if (answer.status == SW_OK && !answer.data.empty())
        return JCOPIdentification::fromData(answer.data);

    // JCOP 3 and before: the answer to this selection has data, usually with an error.
    answer = transmit({CLA_ISO, INS_SELECT, 0x04, 0x00, 0xA0, 0x00, 0x00, 0x01, 0x67,
                       0x41, 0x30, 0x00, 0xFF});
    selectSecurityDomain();
    EXCEPTION_ASSERT_WITH_LOG(
        !answer.data.empty(), CardException,
        "The card is not a JCOP card, or its identification is disabled.");
    return JCOPIdentification::fromOldData(answer.data);
}
}

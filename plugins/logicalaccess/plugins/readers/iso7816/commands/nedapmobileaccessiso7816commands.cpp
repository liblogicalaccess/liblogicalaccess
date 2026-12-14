#include <logicalaccess/plugins/readers/iso7816/commands/nedapmobileaccessiso7816commands.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefciprocessor.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaputils.hpp>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <boost/crc.hpp>

#include <algorithm>
#include <utility>

namespace logicalaccess
{

namespace
{

using NedapConstants::Crypto::AES_BLOCK_SIZE;
using NedapConstants::Crypto::AES_CMAC_TRUNCATED_SIZE;

constexpr std::size_t CRC32_SIZE = 4;

// DESFire status byte appended to the response data for MAC and CRC calculation.
constexpr std::uint8_t DESFIRE_OPERATION_OK = 0x00;

// SW1 of every DESFire native response wrapped in ISO7816.
constexpr std::uint8_t SW1_DESFIRE = 0x91;

std::uint16_t getStatusWord(const ISO7816Response &response)
{
    return static_cast<std::uint16_t>((response.getSW1() << 8) | response.getSW2());
}

/**
 * \brief Encodes a DESFire 24-bit little-endian value.
 */
void appendUInt24(ByteVector &buffer, std::size_t value)
{
    buffer.push_back(static_cast<std::uint8_t>(value & 0xFF));
    buffer.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    buffer.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
}

/**
 * \brief Runs a card exchange and prefixes any card error with the NEDAP operation that failed.
 *
 * The reader result checker throws on known status words (91A0, 91AE...) before the NEDAP status checks run :
 * this keeps its diagnosis and error type, and adds which NEDAP step failed.
 */
template <typename Exchange>
ISO7816Response exchange(const std::string &operation, Exchange &&send)
{
    try
    {
        return send();
    }
    catch (const CardException &e)
    {
        const std::string context = !operation.empty() && operation.back() == '.'
            ? operation.substr(0, operation.size() - 1)
            : operation;

        THROW_EXCEPTION_WITH_LOG(CardException, context + " : " + e.what(), e.error_code());
    }
}

/**
 * \brief DESFire CRC32 (little-endian) over data || status.
 */
bool verifyCrc32(const ByteVector &data, const std::uint8_t *crc)
{
    boost::crc_32_type calculator;
    calculator.process_bytes(data.data(), data.size());
    calculator.process_byte(DESFIRE_OPERATION_OK);

    const std::uint32_t expected = ~calculator.checksum();

    return crc[0] == static_cast<std::uint8_t>(expected & 0xFF) &&
           crc[1] == static_cast<std::uint8_t>((expected >> 8) & 0xFF) &&
           crc[2] == static_cast<std::uint8_t>((expected >> 16) & 0xFF) &&
           crc[3] == static_cast<std::uint8_t>((expected >> 24) & 0xFF);
}

} // namespace

// ----------------------------------------
// Construction
// ----------------------------------------

NedapMobileAccessISO7816Commands::NedapMobileAccessISO7816Commands()
    : NedapMobileAccessCommands(CMD_NEDAP_MOBILE_ACCESS_ISO7816)
{
}

NedapMobileAccessISO7816Commands::NedapMobileAccessISO7816Commands(std::string cmdtype)
    : NedapMobileAccessCommands(std::move(cmdtype))
{
}

std::shared_ptr<ISO7816Commands> NedapMobileAccessISO7816Commands::getISO7816Commands() const
{
    auto commands = std::make_shared<ISO7816ISO7816Commands>();
    commands->setChip(getChip());
    commands->setReaderCardAdapter(getReaderCardAdapter());
    return commands;
}

std::shared_ptr<ISO7816ReaderCardAdapter> NedapMobileAccessISO7816Commands::getISO7816ReaderCardAdapter() const
{
    auto adapter = std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());

    EXCEPTION_ASSERT_WITH_LOG(adapter != nullptr,
        LibLogicalAccessException, "NEDAP Mobile Access requires an ISO7816 reader adapter.");

    return adapter;
}

// ----------------------------------------
// Transport
// ----------------------------------------

ByteVector NedapMobileAccessISO7816Commands::selectISOApplication(const ByteVector &dfName)
{
    EXCEPTION_ASSERT_WITH_LOG(!dfName.empty() && dfName.size() <= NedapConstants::APDU::SHORT_APDU_MAX_DATA_SIZE,
        LibLogicalAccessException, "Invalid ISO7816 DF name.");

    // A new SELECT starts a new transaction.
    endTransaction();

    setTransactionState(NedapTransactionState::Selecting);

    const char *errorMessage = "NEDAP ISO7816 application selection failed.";

    const ISO7816Response response = exchange(errorMessage, [this, &dfName] {
        return getISO7816ReaderCardAdapter()->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_SELECT_FILE,
            P1_SELECT_BY_DFNAME, P2_RETURN_FCI, static_cast<unsigned char>(dfName.size()), dfName, 0x00);
    });

    NedapUtils::validateResponseStatus(response, NedapConstants::StatusWord::SW_ISO7816_SUCCESS, errorMessage);

    setTransactionActive(true);
    setTransactionState(NedapTransactionState::ApplicationSelected);

    return response.getData();
}

ISO7816Response NedapMobileAccessISO7816Commands::sendNativeCommand(unsigned char instruction,
                                                                   const ByteVector &data) const
{
    ensureTransactionActive();

    EXCEPTION_ASSERT_WITH_LOG(data.size() <= NedapConstants::APDU::SHORT_APDU_MAX_DATA_SIZE,
        LibLogicalAccessException, "DESFire command exceeds the short APDU payload size.");

    return getISO7816ReaderCardAdapter()->sendAPDUCommand(NedapConstants::APDU::CLA_DESFIRE, instruction, 0x00, 0x00,
                                                          static_cast<unsigned char>(data.size()), data, 0x00);
}

ByteVector NedapMobileAccessISO7816Commands::receiveAllFrames(unsigned char instruction, const ByteVector &data,
                                                              std::size_t maximumLength, const char *errorMessage) const
{
    ISO7816Response response = exchange(errorMessage, [this, instruction, &data] { return sendNativeCommand(instruction, data); });
    ByteVector result        = response.getData();

    while (getStatusWord(response) == NedapConstants::StatusWord::SW_ADDITIONAL_FRAME)
    {
        EXCEPTION_ASSERT_WITH_LOG(result.size() <= maximumLength,
            LibLogicalAccessException, "DESFire returned more data than expected.");

        response = exchange(errorMessage, [this] {
            return sendNativeCommand(NedapConstants::APDU::INS_ADDITIONAL_FRAME, ByteVector());
        });
        result.insert(result.end(), response.getData().begin(), response.getData().end());
    }

    NedapUtils::validateResponseStatus(response, NedapConstants::StatusWord::SW_SUCCESS, errorMessage);

    EXCEPTION_ASSERT_WITH_LOG(result.size() <= maximumLength,
        LibLogicalAccessException, "DESFire returned more data than expected.");

    return result;
}

// ----------------------------------------
// Transaction
// ----------------------------------------

void NedapMobileAccessISO7816Commands::ensureTransactionActive() const
{
    EXCEPTION_ASSERT_WITH_LOG(isTransactionActive(),
        LibLogicalAccessException, "No active NEDAP Mobile Access transaction.");
}

void NedapMobileAccessISO7816Commands::beginTransaction()
{
    endTransaction();
    setTransactionActive(true);
}

void NedapMobileAccessISO7816Commands::selectNativeApplication(const ByteVector &aid, const char *errorMessage)
{
    // AIDs are written in NEDAP notation (F056C1), but DESFire expects them least significant byte first.
    const ByteVector wireAid(aid.rbegin(), aid.rend());

    setTransactionState(NedapTransactionState::Selecting);

    const ISO7816Response response = exchange(errorMessage, [this, &wireAid] {
        return sendNativeCommand(NedapConstants::APDU::INS_SELECT_APPLICATION, wireAid);
    });

    NedapUtils::validateResponseStatus(response, NedapConstants::StatusWord::SW_SUCCESS, errorMessage);

    // Selecting an application drops any DESFire authentication.
    clearAuthenticationState();
    setTransactionState(NedapTransactionState::ApplicationSelected);
}

void NedapMobileAccessISO7816Commands::closeCardTransaction()
{
    selectNativeApplication(NedapUtils::toByteVector(NedapConstants::AID::MASTER_APPLICATION),
        "Unable to close the NEDAP transaction.");
    endTransaction();

    // Reported until the next transaction starts.
    setTransactionState(NedapTransactionState::Completed);
}

void NedapMobileAccessISO7816Commands::abortCardTransaction() noexcept
{
    try
    {
        if (isTransactionActive())
            closeCardTransaction();
    }
    catch (...)
    {
        // Best effort only : the original error is what the caller needs.
    }

    endTransaction();

    // Reported until the next transaction starts.
    setTransactionState(NedapTransactionState::Failed);
}

void NedapMobileAccessISO7816Commands::endTransaction()
{
    resetSessionState();
}

// ----------------------------------------
// AES mutual authentication (DESFire EV1)
// ----------------------------------------

void NedapMobileAccessISO7816Commands::authenticateAES(std::uint8_t keyNumber, const ByteVector &key)
{
    ensureTransactionActive();

    NedapUtils::validateAESKeySize(key, "NEDAP AES authentication key must contain exactly 16 bytes.");

    // Never retain an earlier authentication session.
    clearAuthenticationState();
    setTransactionState(NedapTransactionState::AuthenticationInProgress);

    const char *errorMessage = "NEDAP AES authentication failed.";

    ISO7816Response response = exchange(errorMessage, [this, keyNumber] {
        return sendNativeCommand(NedapConstants::APDU::INS_AUTHENTICATE, ByteVector(1, keyNumber));
    });

    NedapUtils::validateResponseStatus(response, NedapConstants::StatusWord::SW_ADDITIONAL_FRAME,
        "NEDAP AES authentication did not request an additional frame.");

    const ByteVector encryptedRndB = response.getData();

    EXCEPTION_ASSERT_WITH_LOG(encryptedRndB.size() == AES_BLOCK_SIZE,
        LibLogicalAccessException, "Invalid encrypted RndB challenge.");

    ByteVector rndB = AESHelper::AESDecrypt(encryptedRndB, key, ByteVector(AES_BLOCK_SIZE, 0x00));
    ByteVector rndA(AES_BLOCK_SIZE);
    ByteVector challenge;
    const security::SecureZeroGuard guard({&rndA, &rndB, &challenge});

    EXCEPTION_ASSERT_WITH_LOG(rndB.size() == AES_BLOCK_SIZE,
        LibLogicalAccessException, "Invalid decrypted RndB challenge.");

    EXCEPTION_ASSERT_WITH_LOG(RAND_bytes(rndA.data(), static_cast<int>(rndA.size())) == 1,
        LibLogicalAccessException, "Cryptographically secure random generation failed.");

    // RndA || RndB', chained on the received ciphertext.
    challenge = rndA;
    const ByteVector rotatedRndB = NedapUtils::rotateLeft(rndB);
    challenge.insert(challenge.end(), rotatedRndB.begin(), rotatedRndB.end());

    const ByteVector encryptedChallenge = AESHelper::AESEncrypt(challenge, key, encryptedRndB);

    response = exchange(errorMessage, [this, &encryptedChallenge] {
        return sendNativeCommand(NedapConstants::APDU::INS_ADDITIONAL_FRAME, encryptedChallenge);
    });

    NedapUtils::validateResponseStatus(response, NedapConstants::StatusWord::SW_SUCCESS,
        "NEDAP AES mutual authentication failed.");

    EXCEPTION_ASSERT_WITH_LOG(response.getData().size() == AES_BLOCK_SIZE,
        LibLogicalAccessException, "Invalid encrypted RndA response.");

    const ByteVector rotatedRndA = AESHelper::AESDecrypt(
        response.getData(), key, ByteVector(encryptedChallenge.end() - AES_BLOCK_SIZE, encryptedChallenge.end()));

    EXCEPTION_ASSERT_WITH_LOG(rotatedRndA.size() == AES_BLOCK_SIZE &&
        CRYPTO_memcmp(rotatedRndA.data(), NedapUtils::rotateLeft(rndA).data(), AES_BLOCK_SIZE) == 0,
        LibLogicalAccessException, "NEDAP AES mutual authentication verification failed.");

    // EV1 AES session key : RndA[0..3] || RndB[0..3] || RndA[12..15] || RndB[12..15]
    ByteVector sessionKey(rndA.begin(), rndA.begin() + 4);
    const security::SecureZeroGuard sessionKeyGuard({&sessionKey});

    sessionKey.insert(sessionKey.end(), rndB.begin(), rndB.begin() + 4);
    sessionKey.insert(sessionKey.end(), rndA.begin() + 12, rndA.end());
    sessionKey.insert(sessionKey.end(), rndB.begin() + 12, rndB.end());

    setSessionKeys(sessionKey, ByteVector(AES_BLOCK_SIZE, 0x00));

    setAuthenticated(true);
}

NedapUserAuthenticationStatus NedapMobileAccessISO7816Commands::requestUserAuthentication()
{
    const ByteVector command(1, NedapConstants::APDU::INS_USER_AUTHENTICATION);

    // As every DESFire EV1 command after authentication, EA advances the session IV with its CMAC.
    const ByteVector commandIV = calculateCommandIV(command);

    const ISO7816Response response = exchange("NEDAP user authentication request failed.", [this] {
        return sendNativeCommand(NedapConstants::APDU::INS_USER_AUTHENTICATION, ByteVector());
    });

    setSessionIV(commandIV);

    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == SW1_DESFIRE,
        LibLogicalAccessException, "Invalid NEDAP user authentication response.");

    // A response carrying data ends with its truncated CMAC over data || status, which advances the IV again.
    const ByteVector &data = response.getData();

    if (data.size() >= AES_CMAC_TRUNCATED_SIZE)
    {
        ByteVector macInput(data.begin(), data.end() - AES_CMAC_TRUNCATED_SIZE);
        macInput.push_back(response.getSW2());

        const ByteVector mac = openssl::CMACCrypto::cmac(getSessionKey(), "aes", macInput, commandIV, AES_BLOCK_SIZE);

        EXCEPTION_ASSERT_WITH_LOG(mac.size() == AES_BLOCK_SIZE &&
            CRYPTO_memcmp(data.data() + data.size() - AES_CMAC_TRUNCATED_SIZE, mac.data(), AES_CMAC_TRUNCATED_SIZE) == 0,
            LibLogicalAccessException, "NEDAP user authentication response MAC verification failed.");

        setSessionIV(mac);
    }

    switch (response.getSW2())
    {
    case NedapConstants::Google::UserAuthenticationResponse::ACCEPTED: return NedapUserAuthenticationStatus::Accepted;

    case NedapConstants::Google::UserAuthenticationResponse::PENDING: return NedapUserAuthenticationStatus::Pending;

    default: return NedapUserAuthenticationStatus::Unknown;
    }
}

// ----------------------------------------
// Secure messaging (DESFire EV1 AES)
// ----------------------------------------

ByteVector NedapMobileAccessISO7816Commands::calculateCommandIV(const ByteVector &command) const
{
    EXCEPTION_ASSERT_WITH_LOG(isAuthenticated(),
        LibLogicalAccessException, "DESFire secure messaging requires an authenticated session.");

    const ByteVector iv = openssl::CMACCrypto::cmac(getSessionKey(), "aes", command, getSessionIV(), AES_BLOCK_SIZE);

    EXCEPTION_ASSERT_WITH_LOG(iv.size() == AES_BLOCK_SIZE, LibLogicalAccessException, "Invalid DESFire command CMAC.");

    return iv;
}

ByteVector NedapMobileAccessISO7816Commands::verifyMacResponse(const ByteVector &command, const ByteVector &response,
                                                               std::size_t length)
{
    EXCEPTION_ASSERT_WITH_LOG(response.size() == length + AES_CMAC_TRUNCATED_SIZE,
        LibLogicalAccessException, "NEDAP MAC-protected response has an invalid length.");

    const ByteVector commandIV = calculateCommandIV(command);

    ByteVector data(response.begin(), response.begin() + length);
    ByteVector macInput(data);
    macInput.push_back(DESFIRE_OPERATION_OK);

    const ByteVector mac = openssl::CMACCrypto::cmac(getSessionKey(), "aes", macInput, commandIV, AES_BLOCK_SIZE);

    EXCEPTION_ASSERT_WITH_LOG(mac.size() == AES_BLOCK_SIZE &&
        CRYPTO_memcmp(response.data() + length, mac.data(), AES_CMAC_TRUNCATED_SIZE) == 0,
        LibLogicalAccessException, "NEDAP response MAC verification failed.");

    setSessionIV(mac);
    return data;
}

ByteVector NedapMobileAccessISO7816Commands::decryptResponse(const ByteVector &command, const ByteVector &response,
                                                             std::size_t length)
{
    // data || CRC32 || zero padding, AES block aligned
    const std::size_t expectedSize = ((length + CRC32_SIZE + AES_BLOCK_SIZE - 1) / AES_BLOCK_SIZE) * AES_BLOCK_SIZE;

    EXCEPTION_ASSERT_WITH_LOG(response.size() == expectedSize,
        LibLogicalAccessException, "Invalid encrypted NEDAP response length.");

    ByteVector plaintext = AESHelper::AESDecrypt(response, getSessionKey(), calculateCommandIV(command));
    const security::SecureZeroGuard guard({&plaintext});

    EXCEPTION_ASSERT_WITH_LOG(plaintext.size() == expectedSize,
        LibLogicalAccessException, "NEDAP response decryption failed.");

    ByteVector data(plaintext.begin(), plaintext.begin() + length);

    EXCEPTION_ASSERT_WITH_LOG(verifyCrc32(data, plaintext.data() + length),
        LibLogicalAccessException, "NEDAP encrypted response CRC32 verification failed.");

    EXCEPTION_ASSERT_WITH_LOG(std::all_of(plaintext.begin() + length + CRC32_SIZE, plaintext.end(),
                                          [](std::uint8_t byte) { return byte == 0x00; }),
        LibLogicalAccessException, "Invalid encrypted NEDAP response padding.");

    // Commit the next IV only after successful verification.
    setSessionIV(ByteVector(response.end() - AES_BLOCK_SIZE, response.end()));
    return data;
}

ByteVector NedapMobileAccessISO7816Commands::readData(std::uint8_t fileNumber, std::size_t length,
                                                      EncryptionMode communicationMode)
{
    EXCEPTION_ASSERT_WITH_LOG(length > 0 && length <= NedapConstants::Credential::MAX_NATIVE_VALUE,
        LibLogicalAccessException, "Invalid DESFire read length.");

    ByteVector parameters;
    parameters.reserve(NedapConstants::APDU::DESFIRE_READ_PARAMETERS_SIZE);
    parameters.push_back(fileNumber);
    appendUInt24(parameters, 0); // offset
    appendUInt24(parameters, length);

    const char *errorMessage = "NEDAP ReadData failed.";

    ByteVector command(1, NedapConstants::APDU::INS_READ_DATA);
    command.insert(command.end(), parameters.begin(), parameters.end());

    switch (communicationMode)
    {
    case CM_PLAIN:
    {
        ByteVector data = receiveAllFrames(NedapConstants::APDU::INS_READ_DATA, parameters, length, errorMessage);
        EXCEPTION_ASSERT_WITH_LOG(data.size() == length,
            LibLogicalAccessException, "NEDAP plaintext response length does not match the requested length.");
        return data;
    }

    case CM_MAC:
        return verifyMacResponse(command,
            receiveAllFrames(NedapConstants::APDU::INS_READ_DATA, parameters, length + AES_CMAC_TRUNCATED_SIZE,
                             errorMessage),
            length);

    case CM_ENCRYPT:
        return decryptResponse(command,
            receiveAllFrames(NedapConstants::APDU::INS_READ_DATA, parameters, length + CRC32_SIZE + AES_BLOCK_SIZE,
                             errorMessage),
            length);

    default: THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unsupported NEDAP communication mode.");
    }
}

ByteVector NedapMobileAccessISO7816Commands::readCardUID()
{
    // GetCardUID is only available after authentication and its response is always encrypted.
    const ByteVector command(1, NedapConstants::APDU::INS_GET_CARD_UID);

    return decryptResponse(command,
        receiveAllFrames(NedapConstants::APDU::INS_GET_CARD_UID, ByteVector(), 2 * AES_BLOCK_SIZE,
                         "NEDAP GetCardUID failed."),
        NedapConstants::Crypto::DESFIRE_VIRTUAL_UID_SIZE);
}

// ----------------------------------------
// Credential reading
// ----------------------------------------

NedapCredential NedapMobileAccessISO7816Commands::readCredential()
{
    return readCredential(NedapConfiguration(getConfiguration()));
}

NedapCredential NedapMobileAccessISO7816Commands::readCredential(const NedapConfiguration &configuration)
{
    // Validates the configuration and resets any previous session.
    setConfiguration(configuration);

    NedapCredential credential;
    credential.walletType  = configuration.walletType;
    credential.application = configuration.application;
    credential.format      = configuration.outputFormat;
    credential.usage       = configuration.usage;

    try
    {
        const bool readable = configuration.walletType == NedapWalletType::Apple
            ? authenticateAppleCredential(credential)
            : authenticateGoogleCredential(credential);

        if (readable)
        {
            setTransactionState(NedapTransactionState::Reading);

            credential.cardNumber = readData(getFileNumber(configuration.outputFormat),
                NedapConstants::Credential::CARD_NUMBER_SIZE, getCredentialCommunicationMode());

            NedapUtils::validateCredentialEncoding(credential.cardNumber, configuration.outputFormat);
        }

        EXCEPTION_ASSERT_WITH_LOG(credential.isValid(), LibLogicalAccessException, "Invalid NEDAP credential.");

        closeCardTransaction();
        return credential;
    }
    catch (...)
    {
        abortCardTransaction();
        throw;
    }
}

bool NedapMobileAccessISO7816Commands::authenticateGoogleCredential(NedapCredential &credential)
{
    const NedapGoogleConfiguration &google = getConfiguration().google;

    const ByteVector fciData = selectISOApplication(google.dfName);

    const NedapGoogleFCIProcessingResult fciResult = NedapGoogleFCIProcessor::process(fciData, getConfiguration());

    EXCEPTION_ASSERT_WITH_LOG(fciResult.success() || fciResult.requiresAuthentication(),
        LibLogicalAccessException, "Unable to process Google Wallet FCI : " + fciResult.message);

    const NedapGoogleFCI &fci = fciResult.information;
    setLastFCI(fci);

    credential.uid.assign(fci.uid.begin(), fci.uid.end());
    credential.hasUID = true;

    const ByteVector aid = assignCredentialApplicationId(credential);

    // The DF name only opens the virtual card : the credential application must still be selected natively.
    selectNativeApplication(aid, "NEDAP Google credential application selection failed.");

    ByteVector key;
    const security::SecureZeroGuard guard({&key});

    if (getConfiguration().authenticationMode == NedapAuthenticationMode::StaticKey)
    {
        key = NedapUtils::toByteVector(google.authenticationKeyReference);
    }
    else
    {
        // UID || AID || FCI Info || expiration timestamp
        ByteVector input(fci.uid.begin(), fci.uid.end());
        input.insert(input.end(), aid.begin(), aid.end());
        input.push_back(fci.info);
        input.insert(input.end(), fci.expirationTimestampBytes.begin(), fci.expirationTimestampBytes.end());

        key = calculateDiversifiedKey(google.diversificationKeyReference, input);
    }

    authenticateAES(NedapConstants::Authentication::DEFAULT_KEY_NUMBER, key);

    if (getConfiguration().usage != NedapCredentialUsage::UserAuthentication)
        return true;

    credential.authenticationStatus = requestUserAuthentication();

    // A pending authentication still requires the transaction to be closed, but the credential is not readable.
    if (credential.authenticationStatus == NedapUserAuthenticationStatus::Pending)
        return false;

    EXCEPTION_ASSERT_WITH_LOG(credential.authenticationStatus == NedapUserAuthenticationStatus::Accepted,
        LibLogicalAccessException, "NEDAP device user authentication was not accepted.");

    return true;
}

bool NedapMobileAccessISO7816Commands::authenticateAppleCredential(NedapCredential &credential)
{
    const NedapAppleConfiguration &apple = getConfiguration().apple;
    const bool diversified               = getConfiguration().authenticationMode == NedapAuthenticationMode::Diversified;

    // The wallet credential is selected by ECP, which the reader sends with the TCI in its RF polling loop
    // before the device is activated : there is no APDU selection step. The device then behaves as a DESFire card.
    beginTransaction();

    ByteVector uid;
    ByteVector randomKey;
    ByteVector randomData;
    ByteVector key;

    // Wiped on every exit path, including exceptions.
    const security::SecureZeroGuard guard({&randomKey, &randomData, &key});

    // The UID and random data are only needed to diversify the credential key.
    if (diversified)
    {
        selectNativeApplication(getRandomApplicationId(), "NEDAP Apple random-data application selection failed.");

        randomKey = NedapUtils::toByteVector(apple.randomKeyReference);
        authenticateAES(NedapConstants::Authentication::DEFAULT_KEY_NUMBER, randomKey);

        uid        = readCardUID();
        randomData = readData(getRandomDataFileNumber(), getRandomDataLength(), apple.communicationMode);
    }

    const ByteVector aid = assignCredentialApplicationId(credential);

    selectNativeApplication(aid, "NEDAP Apple credential application selection failed.");

    if (diversified)
    {
        // UID || AID || random data
        ByteVector input(uid);
        input.insert(input.end(), aid.begin(), aid.end());
        input.insert(input.end(), randomData.begin(), randomData.end());

        key = calculateDiversifiedKey(apple.diversificationKeyReference, input);
    }
    else
    {
        key = NedapUtils::toByteVector(apple.authenticationKeyReference);
    }

    authenticateAES(NedapConstants::Authentication::DEFAULT_KEY_NUMBER, key);

    if (!diversified)
        uid = readCardUID();

    credential.uid    = uid;
    credential.hasUID = true;

    // Apple Wallet authenticates the device user before presenting a non-express credential.
    if (getConfiguration().usage == NedapCredentialUsage::UserAuthentication)
        credential.authenticationStatus = NedapUserAuthenticationStatus::Accepted;

    return true;
}

ByteVector NedapMobileAccessISO7816Commands::assignCredentialApplicationId(NedapCredential &credential) const
{
    const ByteVector aid = getCredentialApplicationId();

    EXCEPTION_ASSERT_WITH_LOG(aid.size() == credential.applicationId.size(),
        LibLogicalAccessException, "Invalid NEDAP credential application AID.");

    std::copy(aid.begin(), aid.end(), credential.applicationId.begin());
    return aid;
}

EncryptionMode NedapMobileAccessISO7816Commands::getCredentialCommunicationMode() const
{
    return getConfiguration().walletType == NedapWalletType::Apple ? getConfiguration().apple.communicationMode
                                                               : getConfiguration().google.communicationMode;
}

ByteVector NedapMobileAccessISO7816Commands::calculateDiversifiedKey(const NedapAes128Key &diversificationKey,
                                                                     const ByteVector &diversificationInput) const
{
    using namespace NedapConstants::Crypto;

    // AN10922 pads 0x01 || M to two blocks. Standard CMAC padding gives the same result
    // only when 0x01 || M is longer than one block, which is true for both NEDAP inputs.
    EXCEPTION_ASSERT_WITH_LOG(diversificationInput.size() >= AES_BLOCK_SIZE &&
                                  diversificationInput.size() <= MAX_DIVERSIFICATION_INPUT_SIZE,
        LibLogicalAccessException, "Invalid NEDAP AN10922 diversification input size.");

    ByteVector message;
    message.reserve(1 + diversificationInput.size());
    message.push_back(DIVERSIFICATION_CONSTANT);
    message.insert(message.end(), diversificationInput.begin(), diversificationInput.end());

    ByteVector key = NedapUtils::toByteVector(diversificationKey);
    const security::SecureZeroGuard guard({&key, &message});

    return openssl::CMACCrypto::cmac(key, "aes", message, ByteVector(), AES_CMAC_SIZE);
}

} // namespace logicalaccess
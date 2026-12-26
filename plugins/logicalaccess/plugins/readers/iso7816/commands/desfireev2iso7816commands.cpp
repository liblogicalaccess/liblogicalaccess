#include <sstream>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <cassert>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekeyauthentication.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/signature_helper.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <algorithm>
#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <atomic>
#include <logicalaccess/utils.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/plugins/readers/iso7816/guardswap.hpp>

#include <limits>
#include <algorithm>
#include <logicalaccess/plugins/cards/desfire/transactionmacinput.hpp>
#include <logicalaccess/plugins/cards/desfire/transactionresponse.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>

using namespace logicalaccess;

namespace
{

/**
 * \brief Checks a Credit, Debit or LimitedCredit value : coded on 4 bytes, from 0x00000000 to 0x7FFFFFFF.
 *
 * Checked before anything is sent, with or without tracking : the card rejects any other value, and its rejection
 * would abort the ongoing transaction and end the authentication.
 *
 * \param value Value given by the caller (unsigned for Credit / Debit, signed for LimitedCredit).
 * \return The value as std::int32_t (TMI encoding).
 *
 * \throws LibLogicalAccessException If the value is outside 0x00000000 - 0x7FFFFFFF.
 */
std::int32_t checkedValueOperationValue(std::int64_t value)
{
    EXCEPTION_ASSERT_WITH_LOG(value >= 0 && value <= (std::numeric_limits<std::int32_t>::max)(),
        LibLogicalAccessException, "Credit / Debit / LimitedCredit value must be between 0x00000000 and 0x7FFFFFFF.");

    return static_cast<std::int32_t>(value);
}

/**
 * \brief Adds the "additional access rights" flag (FileOption bit 7) when requested.
 */
EncryptionMode withAdditionalAccessRights(EncryptionMode comSettings, bool multiAccessRights)
{
    constexpr int FILE_OPTION_ADDITIONAL_ACCESS_RIGHTS = 0x80;

    if (!multiAccessRights)
        return comSettings;

    return static_cast<EncryptionMode>(static_cast<int>(comSettings) | FILE_OPTION_ADDITIONAL_ACCESS_RIGHTS);
}

std::uint32_t decodeU24(const unsigned char value[3])
{
    return static_cast<std::uint32_t>(value[0]) |
           (static_cast<std::uint32_t>(value[1]) << 8U) |
           (static_cast<std::uint32_t>(value[2]) << 16U);
}

// ============================================================
// GetCardUID response validation
// ============================================================

/**
 * \brief Parses a GetCardUID response.
 *
 * Supported formats :
 * (1) Legacy format : UID[7]
 * (2) Explicit format :
 *      UIDFormat[1] = 0x00,
 *      UIDLength[1] = 0x04 or 0x0A,
 *      UID[UIDLength]
 * 
 * Supported lengths :
 *     EV2  : 7
 *     EV3  : 4, 7, 10
 *     DUOX : 7, 10
 *
 * \param responseData Decrypted and authenticated response payload
 *
 * \return UID without format metadata
 *
 * \throws LibLogicalAccessException if the response is malformed
 */
ByteVector parseGetCardUIDResponse(const ByteVector &responseData, bool allowFourByteUID, bool allowTenByteUID)
{
    constexpr std::uint8_t UID_FORMAT_STANDARD = 0x00U;

    constexpr std::uint8_t UID_LENGTH_4_BYTES  = 0x04U;
    constexpr std::uint8_t UID_LENGTH_10_BYTES = 0x0AU;

    constexpr std::size_t LEGACY_UID_SIZE = 7U;
    constexpr std::size_t UID_HEADER_SIZE = 2U;

    // Legacy format : raw 7 byte UID
    if (responseData.size() == LEGACY_UID_SIZE)
        return responseData;

    // Explicit UID descriptor
    EXCEPTION_ASSERT_WITH_LOG(responseData.size() >= UID_HEADER_SIZE,
        LibLogicalAccessException, "GetCardUID returned an incomplete UID descriptor.");

    EXCEPTION_ASSERT_WITH_LOG(responseData[0] == UID_FORMAT_STANDARD,
        LibLogicalAccessException, "GetCardUID returned an unsupported UID format.");

    const std::uint8_t uidLength = responseData[1];

    if (uidLength == UID_LENGTH_4_BYTES)
    {
        EXCEPTION_ASSERT_WITH_LOG(allowFourByteUID,
            LibLogicalAccessException, "GetCardUID does not support 4 byte UIDs.");
    }
    else if (uidLength == UID_LENGTH_10_BYTES)
    {
        EXCEPTION_ASSERT_WITH_LOG(allowTenByteUID,
            LibLogicalAccessException, "GetCardUID does not support 10 byte UIDs.");
    }
    else
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "GetCardUID returned an unsupported UID length.");
    }

    // Validate the complete response size.
    const std::size_t expectedResponseSize = UID_HEADER_SIZE + static_cast<std::size_t>(uidLength);

    EXCEPTION_ASSERT_WITH_LOG(responseData.size() == expectedResponseSize,
        LibLogicalAccessException, "GetCardUID returned an inconsistent UID length. Expected " +
            std::to_string(expectedResponseSize) + " bytes, received " + std::to_string(responseData.size()) + " bytes.");

    // Extract UID without format metadata
    return ByteVector(responseData.begin() + UID_HEADER_SIZE, responseData.end());
}

} // namespace

DESFireEV2ISO7816Commands::DESFireEV2ISO7816Commands()
    : DESFireEV1ISO7816Commands(CMD_DESFIREEV2ISO7816)
{
}

DESFireEV2ISO7816Commands::DESFireEV2ISO7816Commands(const std::string &cmd_type)
    : DESFireEV1ISO7816Commands(cmd_type)
{
}

DESFireEV2ISO7816Commands::~DESFireEV2ISO7816Commands()
{
    clearTransactionMACConfiguration();
}

void DESFireEV2ISO7816Commands::changeKeyEV2(uint8_t keysetno, uint8_t keyno,
                                             std::shared_ptr<DESFireKey> newkey)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    std::shared_ptr<DESFireKey> oldkey =
        std::dynamic_pointer_cast<DESFireKey>(crypto->getKey(keysetno, keyno));

    bool samChangeKey = checkChangeKeySAMKeyStorage(keyno, oldkey, newkey);

    if (!samChangeKey && keysetno == 0) // it is the same as ChangeKey
        return changeKey(keyno, newkey);

    std::shared_ptr<DESFireKey> key       = std::make_shared<DESFireKey>(*newkey);

    unsigned char keynobyte = keyno;
    if (keyno == 0 && crypto->d_currentAid == 0)
    {
        keynobyte |= key->getKeyType();
    }

    ByteVector cryptogram;
    if (samChangeKey)
    {
        cryptogram = getChangeKeySAMCryptogram(keyno, key, true, keysetno);
    }
    else
    {
        // The cryptogram uses the current key of the same key set.
        const auto oldKeyDiversify = prepareChangeKey(oldkey, keyno);
        const auto newKeyDiversify = prepareChangeKey(key, keyno);
        // When changing key from another keyset, always force new + old key crypto
        cryptogram = crypto->changeKey_PICC(keynobyte, oldKeyDiversify, key, newKeyDiversify, keysetno);
    }

    ByteVector data;
    data.push_back(keysetno);
    data.push_back(keynobyte);
    data.insert(data.end(), cryptogram.begin(), cryptogram.end());

    ByteVector dd = transmit_plain(DFEV2_INS_CHANGEKEYEV2, data).getData();
    if (dd.size() > 0)
    {
        if (!crypto->verifyMAC(true, dd))
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "MAC verification failed.");
        }
    }

    crypto->setKey(crypto->d_currentAid, keysetno, keyno, newkey);
}

void DESFireEV2ISO7816Commands::authenticate(unsigned char keyno,
                                             std::shared_ptr<DESFireKey> key)
{
    EXCEPTION_ASSERT_WITH_LOG(key != nullptr, LibLogicalAccessException,
                              "Key shall not be null");

    if (key->getKeyType() != DF_KEY_AES)
    {
        DESFireEV1ISO7816Commands::authenticate(keyno, key);
        return;
    }

    // ChangeKey PICC AES -> DES do not work with authenticateEV2First so we use
    // authenticateAES...
    // ... but we don't care too much about this use case, and user can still
    // call authenticateAES on their own.

    EXCEPTION_ASSERT_WITH_LOG(key->getKeyStorage(), LibLogicalAccessException,
                              "EV2 authentication requires a key storage.");
    auto samStorage = std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage());
    if (samStorage && !samStorage->getDumpKey() && !samStorage->getUseOfflineCrypto())
    {
            auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
            crypto->setKey(crypto->d_currentAid, 0, keyno, key);
            DESFireEV2ISO7816Commands::authenticateEV2First(keyno, key);
    }
    else
    {
            authenticateEV2First(keyno, key);
    }
    onAuthenticated();
}

void DESFireEV2ISO7816Commands::authenticateEV2First(
    uint8_t keyno, std::shared_ptr<DESFireKey> currentKey)
{
    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());

    if (!currentKey)
        currentKey = crypto->getDefaultKey(DF_KEY_AES);

    EXCEPTION_ASSERT_WITH_LOG(
        currentKey && currentKey->getKeyType() == DESFireKeyType::DF_KEY_AES,
        LibLogicalAccessException, "Invalid key type: expected DF_KEY_AES");
    EXCEPTION_ASSERT_WITH_LOG(currentKey->getKeyStorage(), LibLogicalAccessException,
                              "EV2 authentication requires a key storage.");
    const DESFireKeyAuthentication::Exchange exchange =
        [this](std::uint8_t instruction, const ByteVector &data) {
            return transmit_plain(instruction, data);
        };
    if (authenticateWithKeyStorage(
            DESFireAuthenticationMode::EV2First, keyno, currentKey, exchange, nullptr))
        return;

    std::shared_ptr<DESFireKey> key = std::make_shared<DESFireKey>(*currentKey);
    ByteVector diversify = getKeyInformations(key, keyno);
    const auto operationKey = prepareAESAuthenticationKey(key, diversify);

    crypto->invalidateAuthentication();
    ByteVector cmd = {keyno, 0}; // LenCap

    auto response = transmit_plain(DFEV2_INS_AUTHENTICATE_EV2_FIRST, cmd);
    EXCEPTION_ASSERT_WITH_LOG(response.getData().size() == 16, LibLogicalAccessException,
                              "Invalid EV2 authentication challenge length.");

    AESCryptoService aes;
    auto rnda           = RandomHelper::bytes(16);
    auto rndb           = aes.aes_decrypt(response.getData(), {}, operationKey);
    EXCEPTION_ASSERT_WITH_LOG(rndb.size() == 16, LibLogicalAccessException,
                              "Invalid EV2 decrypted challenge length.");
    auto challenge_resp = DESFireEV2Crypto::get_challenge_response(rndb, rnda);
    challenge_resp      = aes.aes_encrypt(challenge_resp, {}, operationKey);
    EXCEPTION_ASSERT_WITH_LOG(challenge_resp.size() == 32, LibLogicalAccessException,
                              "Invalid EV2 challenge response length.");
    response            = transmit_plain(DF_INS_ADDITIONAL_FRAME, challenge_resp);
    EXCEPTION_ASSERT_WITH_LOG(response.getData().size() == 32, LibLogicalAccessException,
                              "Invalid EV2 authentication response length.");
    auto decdata = aes.aes_decrypt(response.getData(), {}, operationKey);
    EXCEPTION_ASSERT_WITH_LOG(decdata.size() == 32, LibLogicalAccessException,
                              "Invalid EV2 decrypted response length.");

    // throw on error.
    auto ti = DESFireEV2Crypto::auth_ev2_part2(decdata, rnda);

    crypto->generateSessionKey(operationKey, rnda, rndb);
    crypto->setTI(ti);
    crypto->setCmdCtr(0);

    getDESFireChip()->getCrypto()->d_auth_method  = CryptoMethod::CM_EV2;
    getDESFireChip()->getCrypto()->d_currentKeyNo = keyno;

    crypto->setKey(crypto->d_currentAid, 0, keyno, key);
}

ISO7816Response DESFireEV2ISO7816Commands::transmit(unsigned char cmd,
                                                    const ByteVector &buf,
                                                    unsigned char lc, bool forceLc)
{
    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
    if (!usesEV2Crypto(crypto->d_auth_method))
        return DESFireEV1ISO7816Commands::transmit(cmd, buf, lc, forceLc);

    auto command = crypto->generateMAC(cmd, buf);
    command.insert(command.begin(), buf.begin(), buf.end());
    auto result = transmit_plain(cmd, command);

    // 0x0C has a command specific meaning and result checker lets it through (non-error for the transaction commands).
    // It comes without response MAC, and the card ends the EV2 authentication (next MAC protected command is rejected).
    // Mirror it, so that the next command is not sent with a session the card no longer has.
    constexpr unsigned char STATUS_0C = 0x0C;
    if (result.getSW2() == STATUS_0C)
    {
        crypto->invalidateAuthentication();

        // CommitTransaction / AbortTransaction : not an error (the caller decides)
        if ((cmd == DF_COMMIT_TRANSACTION || cmd == DF_INS_ABORT_TRANSACTION) && result.getData().empty())
        {
            LOG(LogLevel::INFOS) << "No change (0x0C) : the card ended the authentication.";
            return result;
        }

        // Any other command (ProximityCheck, ...) : 0x0C is a format error, never a success
        onCardCommandFailed();
        THROW_EXCEPTION_WITH_LOG(CardException, "Command format error (0x0C) : the card rejected command " +
                                                    BufferHelper::getHex(ByteVector{cmd}) + ".");
    }

    crypto->verifyMAC(true, result.getData());

    return ISO7816Response(
        ByteVector(result.getData().begin(), result.getData().end() - 8), result.getSW1(),
        result.getSW2());
}

ISO7816Response DESFireEV2ISO7816Commands::transmit_nomacv(unsigned char cmd,
                                                           const ByteVector &buf,
                                                           unsigned char lc, bool forceLc)
{
    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
    if (!usesEV2Crypto(crypto->d_auth_method))
        return DESFireEV1ISO7816Commands::transmit_nomacv(cmd, buf, lc, forceLc);

    auto command = crypto->generateMAC(cmd, buf);
    command.insert(command.begin(), buf.begin(), buf.end());
    auto result = transmit_plain(cmd, command);

    return result;
}

ISO7816Response DESFireEV2ISO7816Commands::handleReadCmd(unsigned char cmd,
                                                         const ByteVector &data,
                                                         EncryptionMode mode)
{
    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
    if (!usesEV2Crypto(crypto->d_auth_method) || mode != CM_PLAIN)
        return DESFireEV1ISO7816Commands::handleReadCmd(cmd, data, mode);

    auto result = transmit_plain(cmd, data); // EV2 has a real plain mode
    crypto->setCmdCtr(crypto->getCmdCtr() + 1);
    return result;
}

ByteVector DESFireEV2ISO7816Commands::handleReadData(unsigned char err,
                                                     const ByteVector &firstMsg,
                                                     unsigned int length,
                                                     EncryptionMode mode)
{
    auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
    if (!usesEV2Crypto(crypto->d_auth_method) || mode != CM_PLAIN)
        return DESFireEV1ISO7816Commands::handleReadData(err, firstMsg, length, mode);

    // EV2 has a real plain mode
    ByteVector ret = firstMsg;
    while (err == DF_INS_ADDITIONAL_FRAME)
    {
        auto data = transmit_plain(DF_INS_ADDITIONAL_FRAME);
        err       = data.getSW2();
        ret.insert(ret.end(), data.getData().begin(), data.getData().end());
    }

    return ret;
}

size_t DESFireEV2ISO7816Commands::getWriteFrameLength() const
{
    return DESFIREEV1_CLEAR_DATA_LENGTH_CHUNK - 8;
}

unsigned char DESFireEV2ISO7816Commands::getCardInstruction(unsigned char cmd) const
{
    return cmd;
}

void DESFireEV2ISO7816Commands::handleWriteData(unsigned char cmd,
                                                const ByteVector &parameters,
                                                const ByteVector &data,
                                                EncryptionMode mode)
{
    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
    if (!usesEV2Crypto(crypto->d_auth_method))
        return DESFireEV1ISO7816Commands::handleWriteData(cmd, parameters, data, mode);

    ByteVector command;
    const size_t DESFIRE_EV1_CLEAR_DATA_LENGTH_CHUNK = getWriteFrameLength();

    crypto->initBuf();

    ByteVector cmdBuffer;
    ISO7816Response result;
    cmdBuffer.insert(cmdBuffer.end(), parameters.begin(), parameters.end());

    // Calcul the full data to send
    switch (mode)
    {
    case CM_PLAIN:
    {
        cmdBuffer.insert(cmdBuffer.end(), data.begin(), data.end());
    }
    break;

    case CM_MAC:
    {
        command.insert(command.end(), parameters.begin(), parameters.end());
        command.insert(command.end(), data.begin(), data.end());
        auto mac = crypto->generateMAC(cmd, command);
        cmdBuffer.insert(cmdBuffer.end(), data.begin(), data.end());
        cmdBuffer.insert(cmdBuffer.end(), mac.begin(), mac.end());
    }
    break;

    case CM_ENCRYPT:
    {
        ByteVector encparameters;
        encparameters.push_back(cmd);
        encparameters.insert(encparameters.end(), parameters.begin(), parameters.end());
        auto edata = crypto->desfireEncrypt(data, encparameters);
        cmdBuffer.insert(cmdBuffer.end(), edata.begin(), edata.end());
    }
    break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Unknown DESFire crypto mode.");
    }


    size_t pos = 0;
    do
    {
        // Send the data little by little
        size_t pkSize =
            ((cmdBuffer.size() - pos) >= (DESFIRE_EV1_CLEAR_DATA_LENGTH_CHUNK))
                ? (DESFIRE_EV1_CLEAR_DATA_LENGTH_CHUNK)
                : (cmdBuffer.size() - pos);

        command = ByteVector(cmdBuffer.begin() + pos, cmdBuffer.begin() + pos + pkSize);

        if (command.size() == 0)
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "Data requested but no more data to send.");

        result = transmit_plain(pos == 0 ? cmd : DF_INS_ADDITIONAL_FRAME, command);

        pos += pkSize;
    } while (result.getSW2() == DF_INS_ADDITIONAL_FRAME);

    if (result.getSW2() != 0x00)
    {
        std::ostringstream message; // Same text as the former "Unknown error: %x"
        message << "Unknown error: " << std::hex << static_cast<unsigned int>(result.getSW2());
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, message.str());
    }

    if (result.getData().size() > 0 && mode != CM_PLAIN)
    {
        if (!crypto->verifyMAC(true, result.getData()))
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "MAC verification failed.");
        }
    }
    else
    {
        // PLAIN
        crypto->setCmdCtr(crypto->getCmdCtr() + 1);
    }
}

void DESFireEV2ISO7816Commands::changeKey(unsigned char keyno,
                                          std::shared_ptr<DESFireKey> newkey)
{
    DESFireEV1ISO7816Commands::changeKey(keyno, newkey);
}

void DESFireEV2ISO7816Commands::createApplication(
    unsigned int aid, DESFireKeySettings settings, unsigned char maxNbKeys,
    DESFireKeyType cryptoMethod, FidSupport fidSupported, unsigned short isoFID,
    ByteVector isoDFName, unsigned char numberKeySets, unsigned char maxKeySize,
    unsigned char actualkeySetVersion, unsigned char rollkeyno,
    bool specificCapabilityData, bool specificVCKeys)
{
    ByteVector command;
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    DESFireLocation::convertUIntToAid(aid, command);
    command.push_back(static_cast<unsigned char>(settings)); // keySett1
    command.push_back(static_cast<unsigned char>((maxNbKeys & 0x0f) | fidSupported |
                                                 cryptoMethod)); // keySett2

    unsigned char keysett3 = (numberKeySets != 0);
    if (keysett3 || specificVCKeys || specificCapabilityData)
    {
        command[4] |= 0x10; // enable KeySett3 on keySett2 flag
        keysett3 |= specificVCKeys ? 0x02 : 0x00;
        keysett3 |= specificCapabilityData ? 0x04 : 0x00;
        command.push_back(static_cast<unsigned char>(keysett3)); // keySett3
    }

    if (numberKeySets != 0)
    {
        command.push_back(static_cast<unsigned char>(actualkeySetVersion)); // AKSVersion
        command.push_back(static_cast<unsigned char>(numberKeySets));       // NoKeySets

        if (maxKeySize == 0)
        {
            maxKeySize = 16; // AES - DES
            if (cryptoMethod == DF_KEY_3K3DES)
                maxKeySize = 24;
        }
        command.push_back(static_cast<unsigned char>(maxKeySize));       // MaxKeySize
        command.push_back(static_cast<unsigned char>(rollkeyno & 0x07)); // AppKeySetSett
    }

    if (isoFID != 0x00)
    {
        command.push_back(static_cast<unsigned char>((isoFID & 0xff00) >> 8));
        command.push_back(static_cast<unsigned char>(isoFID & 0xff));
    }
    if (isoDFName.size() > 0)
    {
        command.insert(command.end(), isoDFName.begin(), isoDFName.end());
    }

    transmit(DF_INS_CREATE_APPLICATION, command);

    crypto->createApplication(aid, numberKeySets + 1, maxNbKeys, cryptoMethod);
}

void DESFireEV2ISO7816Commands::initializeKeySet(uint8_t keySetNo,
                                                DESFireKeyType keySetType)
{
    ByteVector parameters;

    parameters.push_back(keySetNo & 0x07);
    uint8_t keySetTypeValue = 0x00;
    switch (keySetType)
    {
    case DF_KEY_DES: keySetTypeValue = 0x00; break;
    case DF_KEY_3K3DES: keySetTypeValue = 0x01; break;
    case DF_KEY_AES: keySetTypeValue = 0x02; break;
    default: THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unknown keytype.");
    }

    parameters.push_back(keySetTypeValue);

    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());

    handleWriteData(DFEV2_INS_INITIALIZEKEYSET, parameters, {}, CM_MAC);

    crypto->duplicateCurrentKeySet(keySetNo);
    crypto->setKeySetCryptoType(keySetNo, keySetType);
}

void DESFireEV2ISO7816Commands::rollKeySet(uint8_t keySetNo)
{
    ByteVector parameters;

    parameters.push_back(keySetNo);

    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());

    handleWriteData(DFEV2_INS_ROLLKEYSET, parameters, {}, CM_MAC);

    onTransactionAborted(); // RollKeySet implicitly aborts the transaction

    crypto->duplicateKeySet(0, keySetNo);
}

void DESFireEV2ISO7816Commands::finalizeKeySet(uint8_t keySetNo, uint8_t keySetVersion)
{
    ByteVector parameters;

    parameters.push_back(keySetNo);
    parameters.push_back(keySetVersion);

    handleWriteData(DFEV2_INS_FINALIZEKEYSET, parameters, {}, CM_MAC);
}


void DESFireEV2ISO7816Commands::changeFileSettings(
    unsigned char fileno, EncryptionMode comSettings,
    std::vector<DESFireAccessRights> accessRights)
{
    EXCEPTION_ASSERT_WITH_LOG(accessRights.size() > 0 && accessRights.size() <= 8,
                              LibLogicalAccessException,
                              "Invalid accessrights has been provided.");

    if (accessRights.size() == 1)
        return DESFireEV1ISO7816Commands::changeFileSettings(fileno, comSettings,
                                                             accessRights[0], false);

    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    ByteVector command;

    unsigned char fileOpt = static_cast<unsigned char>(comSettings);
    fileOpt |= 0x80; // Multi access rights
    command.push_back(fileOpt);

    short ar = AccessRightsInMemory(accessRights[0]);
    BufferHelper::setUShort(command, ar);

    command.push_back(static_cast<unsigned char>(accessRights.size() - 1));
    for (int x = 1; x < static_cast<int>(accessRights.size()); ++x)
    {
        ar = AccessRightsInMemory(accessRights[x]);
        BufferHelper::setUShort(command, ar);
    }
    
    ByteVector param;
    param.push_back(static_cast<unsigned char>(fileno));

    transmit_full(DF_INS_CHANGE_FILE_SETTINGS, command, param).getData();
}

void DESFireEV2ISO7816Commands::createStdDataFile(unsigned char fileno,
                                                  EncryptionMode comSettings,
                                                  const DESFireAccessRights &accessRights,
                                                  unsigned int fileSize,
                                                  unsigned short isoFID,
                                                  bool multiAccessRights)
{
    DESFireEV1ISO7816Commands::createStdDataFile(fileno, withAdditionalAccessRights(comSettings, multiAccessRights), accessRights,
                                                 fileSize, isoFID);
}

void DESFireEV2ISO7816Commands::createBackupFile(unsigned char fileno,
                                                 EncryptionMode comSettings,
                                                 const DESFireAccessRights &accessRights,
                                                 unsigned int fileSize,
                                                 unsigned short isoFID,
                                                 bool multiAccessRights)
{
    DESFireEV1ISO7816Commands::createBackupFile(fileno, withAdditionalAccessRights(comSettings, multiAccessRights), accessRights,
                                                fileSize, isoFID);
}

void DESFireEV2ISO7816Commands::createLinearRecordFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, unsigned int fileSize,
    unsigned int maxNumberOfRecords, unsigned short isoFID, bool multiAccessRights)
{
    DESFireEV1ISO7816Commands::createLinearRecordFile(fileno, withAdditionalAccessRights(comSettings, multiAccessRights),
                                                      accessRights, fileSize, maxNumberOfRecords, isoFID);
}

void DESFireEV2ISO7816Commands::createCyclicRecordFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, unsigned int fileSize,
    unsigned int maxNumberOfRecords, unsigned short isoFID, bool multiAccessRights)
{
    DESFireEV1ISO7816Commands::createCyclicRecordFile(fileno, withAdditionalAccessRights(comSettings, multiAccessRights),
                                                      accessRights, fileSize, maxNumberOfRecords, isoFID);
}

void DESFireEV2ISO7816Commands::createTransactionMACFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, std::shared_ptr<DESFireKey> tmkey)
{
    EXCEPTION_ASSERT_WITH_LOG(tmkey != nullptr,
        LibLogicalAccessException, "CreateTransactionMACFile requires a non-null TMAC key.");

    const auto keyData = tmkey->getData();

    EXCEPTION_ASSERT_WITH_LOG(keyData.size() == 16,
        LibLogicalAccessException, "EV Transaction MAC requires a 16-byte AES-128 key.");

    ByteVector parameters;
    parameters.reserve(5);

    parameters.push_back(fileno);                                  // FileNo
    parameters.push_back(static_cast<unsigned char>(comSettings)); // FileOption
    const short accessRightsValue = AccessRightsInMemory(accessRights);
    BufferHelper::setUShort(parameters, accessRightsValue); // AccessRights
    parameters.push_back(static_cast<unsigned char>(0x02)); // TMKeyOption AES only atm

    ByteVector data = keyData;               // TMKey
    data.push_back(tmkey->getKeyVersion());  // TMKeyVer

    transmit_full(DFEV2_INS_CREATE_TRANSACTION_MAC_FILE, data, parameters);

    onTransactionAborted(); // CreateTransactionMACFile implicitly aborts the transaction
}

void DESFireEV2ISO7816Commands::createDelegatedApplication(
    std::pair<ByteVector, ByteVector> damInfo, unsigned int aid, unsigned short DAMSlotNo,
    unsigned char DAMSlotVersion, unsigned short quotatLimit, DESFireKeySettings settings,
    unsigned char maxNbKeys, DESFireKeyType cryptoMethod, FidSupport fidSupported,
    unsigned short isoFID, ByteVector isoDFName, unsigned char numberKeySets,
    unsigned char maxKeySize, unsigned char actualkeySetVersion, unsigned char rollkeyno,
    bool specificCapabilityData, bool specificVCKeys)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    auto command = createDelegatedApplicationParam(
        aid, DAMSlotNo, DAMSlotVersion, quotatLimit, settings, maxNbKeys, cryptoMethod,
        fidSupported, isoFID, isoDFName, numberKeySets, maxKeySize, actualkeySetVersion,
        rollkeyno, specificCapabilityData, specificVCKeys);

    auto result = transmit_plain(DFEV2_INS_CREATE_DELEGATED_APPLICATION, command);
    EXCEPTION_ASSERT_WITH_LOG(result.getSW2() == DF_INS_ADDITIONAL_FRAME,
                              LibLogicalAccessException,
                              "CreateDelegatedApplication part 1 failed.");

    command.clear();
    command.insert(command.end(), damInfo.first.begin(), damInfo.first.end());
    command.insert(command.end(), damInfo.second.begin(), damInfo.second.end());

    transmit_plain(DF_INS_ADDITIONAL_FRAME, command);

    crypto->createApplication(aid, numberKeySets + 1, maxNbKeys, cryptoMethod);
}

ByteVector DESFireEV2ISO7816Commands::createDelegatedApplicationParam(
    unsigned int aid, unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
    unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
    DESFireKeyType cryptoMethod, FidSupport fidSupported, unsigned short isoFID,
    ByteVector isoDFName, unsigned char numberKeySets, unsigned char maxKeySize,
    unsigned char actualkeySetVersion, unsigned char rollkeyno,
    bool specificCapabilityData, bool specificVCKeys)
{
    ByteVector command;
    DESFireLocation::convertUIntToAid(aid, command);               // AID
    BufferHelper::setUShort(command, DAMSlotNo);                   // DAMSlotNo
    command.push_back(static_cast<unsigned char>(DAMSlotVersion)); // DAMSlotVersion
    BufferHelper::setUShort(command, quotatLimit);                 // quotatLimit
    command.push_back(static_cast<unsigned char>(settings));       // keySett1
    command.push_back(static_cast<unsigned char>((maxNbKeys & 0x0f) | fidSupported |
                                                 cryptoMethod)); // keySett2

    unsigned char keysett3 = (numberKeySets != 0);
    if (keysett3)
    {
        command[9] |= 0x10; // enable KeySett3 on keySett2 flag
        keysett3 |= specificCapabilityData ? 0x02 : 0x00;
        keysett3 |= specificVCKeys ? 0x04 : 0x00;
        command.push_back(static_cast<unsigned char>(keysett3)); // keySett3
    }

    if (numberKeySets != 0)
    {
        command.push_back(static_cast<unsigned char>(actualkeySetVersion)); // AKSVersion
        command.push_back(static_cast<unsigned char>(numberKeySets));       // NoKeySets

        if (maxKeySize == 0)
        {
            maxKeySize = 16; // AES - DES
            if (cryptoMethod == DF_KEY_3K3DES)
                maxKeySize = 24;
        }
        command.push_back(static_cast<unsigned char>(maxKeySize));       // MaxKeySize
        command.push_back(static_cast<unsigned char>(rollkeyno & 0x07)); // AppKeySetSett
    }

    if (isoFID != 0x00)
    {
        command.push_back(static_cast<unsigned char>((isoFID & 0xff00) >> 8));
        command.push_back(static_cast<unsigned char>(isoFID & 0xff));
    }
    if (isoDFName.size() > 0)
    {
        command.insert(command.end(), isoDFName.begin(), isoDFName.end());
    }

    return command;
}

std::pair<ByteVector, ByteVector> DESFireEV2ISO7816Commands::createDAMChallenge(
    std::shared_ptr<DESFireKey> DAMMACKey, std::shared_ptr<DESFireKey> DAMENCKey,
    std::shared_ptr<DESFireKey> DAMDefaultKey, unsigned int aid, unsigned short DAMSlotNo,
    unsigned char DAMSlotVersion, unsigned short quotatLimit, DESFireKeySettings settings,
    unsigned char maxNbKeys, DESFireKeyType cryptoMethod, FidSupport fidSupported,
    unsigned short isoFID, ByteVector isoDFName, unsigned char numberKeySets,
    unsigned char maxKeySize, unsigned char actualkeySetVersion, unsigned char rollkeyno,
    bool specificCapabilityData, bool specificVCKeys)
{
    ByteVector command;
    command.push_back(DFEV2_INS_CREATE_DELEGATED_APPLICATION); // CMD
    auto createDelegatedApplicationParamTmp = createDelegatedApplicationParam(
        aid, DAMSlotNo, DAMSlotVersion, quotatLimit, settings, maxNbKeys, cryptoMethod,
        fidSupported, isoFID, isoDFName, numberKeySets, maxKeySize, actualkeySetVersion,
        rollkeyno, specificCapabilityData, specificVCKeys);
    command.insert(command.end(), createDelegatedApplicationParamTmp.begin(),
                   createDelegatedApplicationParamTmp.end());

    // DAM MAC is created using session EV1 & EV2 algo but not with current session key
    // so we create a DESFireEV2Crypto and set the DAM Keys
    auto cryptoTmp = std::make_shared<DESFireEV2Crypto>();
    if (DAMMACKey->getKeyType() == DF_KEY_AES)
    {
        cryptoTmp->d_cipher.reset(new openssl::AESCipher());
        cryptoTmp->d_auth_method = CM_EV2;
    }
    else
    {
        cryptoTmp->d_cipher.reset(new openssl::DESCipher());
        cryptoTmp->d_auth_method = CM_EV1;
        cryptoTmp->d_mac_size    = 8;
    }

    // Generate encK
    ByteVector keybuffer = DAMDefaultKey->getData();
    keybuffer.resize(24);
    keybuffer.push_back(DAMDefaultKey->getKeyVersion());
    auto randomBytes = RandomHelper::bytes(7);
    keybuffer.insert(keybuffer.begin(), randomBytes.begin(), randomBytes.end());
    cryptoTmp->d_sessionKey = DAMENCKey->getData();
    cryptoTmp->d_lastIV.clear();
    cryptoTmp->d_lastIV.resize(cryptoTmp->d_cipher->getBlockSize(), 0x00);
    ByteVector encK = cryptoTmp->desfireEncrypt(keybuffer, {}, false);

    // Add encK to mac buffer
    command.insert(command.end(), encK.begin(), encK.end());
    cryptoTmp->d_sessionKey    = DAMMACKey->getData();
    cryptoTmp->d_macSessionKey = DAMMACKey->getData();
    cryptoTmp->d_lastIV.clear();
    cryptoTmp->d_lastIV.resize(cryptoTmp->d_cipher->getBlockSize(), 0x00);
    auto dammac = cryptoTmp->generateMAC(DFEV2_INS_CREATE_DELEGATED_APPLICATION, command);

    return std::pair<ByteVector, ByteVector>(encK, dammac);
}

ByteVector DESFireEV2ISO7816Commands::getKeyVersion(uint8_t keysetno, uint8_t keyno)
{
    ByteVector command;

    if (keysetno == 0 && keyno == 0) // Ket set versions retrieval
        keysetno = 0x80;

    keyno |= 0x40; // We always add keysetno

    command.push_back(keyno);
    command.push_back(keysetno);

    auto result = transmit(DF_INS_GET_KEY_VERSION, command);
    EXCEPTION_ASSERT_WITH_LOG(result.getData().size() > 0, LibLogicalAccessException,
                              "Invalid response for getKeyVersion.");
    return result.getData();
}

void DESFireEV2ISO7816Commands::setConfiguration(bool formatCardEnabled,
                                                 bool randomIdEnabled,
                                                 bool PCMandatoryEnabled,
                                                 bool AuthVCMandatoryEnabled)
{
    ResultCheckerSwapper<SetConfiguration0ResultChecker> swapper(*getReaderCardAdapter());

    ByteVector command(1);
    command[0] = (formatCardEnabled ? 0x00u : 0x01u) | (randomIdEnabled ? 0x02u : 0x00u) |
                 (PCMandatoryEnabled ? 0x04u : 0x00u) |
                 (AuthVCMandatoryEnabled ? 0x08u : 0x00u);

    ByteVector param;
    param.push_back(0x00); // PICC App key config
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

void DESFireEV2ISO7816Commands::setConfiguration(uint8_t sak1, uint8_t sak2)
{
    ByteVector command;
    command.push_back(sak1);
    command.push_back(sak2);

    ByteVector param;
    param.push_back(0x03); // SAK Configuration
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

void DESFireEV2ISO7816Commands::setConfiguration(bool D40SecureMessagingEnabled,
                                                 bool EV1SecureMessagingEnabled,
                                                 bool EV2ChainedWritingEnabled)
{
    ByteVector command(2);
    command[1] = ((D40SecureMessagingEnabled) ? 0x00 : 0x01) |
                 ((EV1SecureMessagingEnabled) ? 0x00 : 0x02) |
                 ((EV2ChainedWritingEnabled) ? 0x00 : 0x04);

    ByteVector param;
    param.push_back(0x04); // Secure messaging
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

void DESFireEV2ISO7816Commands::setConfigurationPDCap(uint8_t pdcap1_1, uint8_t pdcap2_5,
                                                      uint8_t pdcap2_6)
{
    ByteVector command(10);
    command[0] = pdcap2_6;
    command[1] = pdcap2_5;
    command[6] = pdcap1_1;
    std::reverse(std::begin(command), std::end(command));

    ByteVector param;
    param.push_back(0x05); // PDCap
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

// TODO CALCUL DAMMAC
void DESFireEV2ISO7816Commands::setConfiguration(ByteVector DAMMAC,
                                                 ByteVector ISODFNameOrVCIID)
{
    EXCEPTION_ASSERT_WITH_LOG(
        (DAMMAC.size() == 8 || DAMMAC.size() == 0) && ISODFNameOrVCIID.size() > 0 &&
            ISODFNameOrVCIID.size() <= 0x10,
        LibLogicalAccessException, "Wrong size of DAMMAC or ISODFName");

    ByteVector command;
    command.insert(command.end(), DAMMAC.begin(), DAMMAC.end());
    command.resize(DAMMAC.size() + 0x10);
    std::copy(ISODFNameOrVCIID.rbegin(), ISODFNameOrVCIID.rend(), command.rbegin());
    // command.insert(command.end(), ISODFName.begin(), ISODFName.end());
    command.push_back(static_cast<unsigned char>(ISODFNameOrVCIID.size()));
    // std::reverse(std::begin(command), std::end(command));

    ByteVector param;
    param.push_back(0x06); // DFNames / VCIID
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

void DESFireEV2ISO7816Commands::proximityCheck(std::shared_ptr<DESFireKey> key,
                                               const uint8_t chunk_size)
{
    assert(chunk_size == 1 || chunk_size == 2 || chunk_size == 4 || chunk_size == 8);
    ByteVector keydata;
    if (!key)
    {
        if (getDESFireChip()->getCrypto()->d_auth_method == CryptoMethod::CM_EV2)
        {
            auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(getDESFireChip()->getCrypto());
            if (crypto->d_macSessionKey.size() >= 16)
            {
                keydata = crypto->d_macSessionKey;
            }
        }
        else if ((getDESFireChip()->getCrypto()->d_auth_method & CryptoMethod::CM_EV1) == CryptoMethod::CM_EV1 &&
            getDESFireChip()->getCrypto()->d_sessionKey.size() >= 16)
        {
            keydata = getDESFireChip()->getCrypto()->d_sessionKey;
        }
        
        if (keydata.size() == 0)
        {
            key = getDESFireChip()->getCrypto()->getKey(0, DFEV2_PROXIMITY_CHECK_KEY_NO);
            EXCEPTION_ASSERT_WITH_LOG(key != nullptr, LibLogicalAccessException,
                              "No ProximityCheck specified nor found");
            keydata = key->getData();
        }
    }
    else
    {
        keydata = key->getData();
    }
    EXCEPTION_ASSERT_WITH_LOG(keydata.size() > 0, LibLogicalAccessException,
                              "The key used for proximity check cannot be determined");

    // Bytes we compute our MAC over. This is built over multiple commands.
    ByteVector MAC_SOURCE;
    MAC_SOURCE.push_back(DFEV2_INS_VERIFY_PC);

    // PreparePC
    auto resp = transmit_plain(DFEV2_INS_PREPARE_PC);
    EXCEPTION_ASSERT_WITH_LOG(resp.getData().size() >= 3, LibLogicalAccessException,
                              "Not enough byte in response");
    uint8_t option = resp.getData()[0];
    MAC_SOURCE.push_back(option);

    // Time card claim it will take to answer.
    uint16_t published_response_time = resp.getData()[1] << 8u | resp.getData()[2];
    MAC_SOURCE.push_back(resp.getData()[1]);
    MAC_SOURCE.push_back(resp.getData()[2]);

    bool has_pps1_byte = option & 0x01u;
    uint8_t pps1_byte;
    if (has_pps1_byte)
    {
        EXCEPTION_ASSERT_WITH_LOG(resp.getData().size() == 4, LibLogicalAccessException,
                                  "Not enough byte in response");
        pps1_byte = resp.getData()[3];
        MAC_SOURCE.push_back(pps1_byte);
    }

    // Proximity checks

    // Our random
    auto rnd_c = RandomHelper::bytes(8);
    // Card random, populated over multiple calls.
    ByteVector rnd_r;

    uint8_t byte_transferred = 0;
    while (byte_transferred != 8)
    {
        ByteVector cmd;
        cmd.push_back(chunk_size);
        assert(byte_transferred + chunk_size <= rnd_c.size());
        cmd.insert(cmd.end(), rnd_c.begin() + byte_transferred,
                   rnd_c.begin() + byte_transferred + chunk_size);

        {
            // Timing verification hack.

            // Most of the time we will be using a PCSC transport, therefore
            // I think we can only measure the time of whole command/response
            // transaction. Therefore we are doubling the published response.
            // It might prove to not be enough because of all the
            // layers between here and the RFID communication layer.
            ElapsedTimeCounter etc;
            resp              = transmit_plain(DFEV2_INS_PROXIMITY_CHECK, cmd);
            auto elapsed_usec = etc.elapsed_micro();
            if (elapsed_usec >
                published_response_time *
                    Settings::getInstance()->ProximityCheckResponseTimeMultiplier)
            {
                throw LibLogicalAccessException(
                    "Proximity check failed. Took " + std::to_string(elapsed_usec) +
                    " instead of " +
                    std::to_string(
                        published_response_time *
                        Settings::getInstance()->ProximityCheckResponseTimeMultiplier));
            }
        }

        // Card send us back exactly as many bytes as we sent it.
        EXCEPTION_ASSERT_WITH_LOG(resp.getData().size() == chunk_size,
                                  LibLogicalAccessException,
                                  "Unexpected number of bytes in response");
        rnd_r.insert(rnd_r.end(), resp.getData().begin(), resp.getData().end());

        MAC_SOURCE.insert(MAC_SOURCE.end(), resp.getData().begin(), resp.getData().end());
        MAC_SOURCE.insert(MAC_SOURCE.end(), rnd_c.begin() + byte_transferred,
                          rnd_c.begin() + byte_transferred + chunk_size);

        byte_transferred += chunk_size;
    }

    // Verify PC
    auto mac = DESFireEV2Crypto::truncateMAC(openssl::CMACCrypto::cmac(keydata, "aes", MAC_SOURCE));
    resp = transmit_plain(DFEV2_INS_VERIFY_PC, mac);

    // Now verify the MAC sent by the card.
    // This mac is computed over the same data, except the first byte where the card
    // uses 0x90 instead of 0xFD
    MAC_SOURCE[0]  = 0x90;
    auto mac_verif = DESFireEV2Crypto::truncateMAC(openssl::CMACCrypto::cmac(keydata, "aes", MAC_SOURCE));

    // The verif should match what the card sent us, otherwise PC check fails.
    EXCEPTION_ASSERT_WITH_LOG(mac_verif == resp.getData(), LibLogicalAccessException,
                              "Proximity Check failed. Cannot verify PICC provided MAC");
}

void DESFireEV2ISO7816Commands::selectApplication(unsigned int aid)
{
    // Selection always ends the ongoing transaction (even a failed one, or a reselection of the same application)
    try
    {
        DESFireISO7816Commands::selectApplication(aid);
    }
    catch (...)
    {
        resetApplicationTransactionState();
        throw;
    }

    resetApplicationTransactionState();
}

void DESFireEV2ISO7816Commands::selectApplication(unsigned int aid1, unsigned int aid2)
{
    // TODO this function will be part of a larger refactor. Leave the selection itself as is for now !
    // Two application selection is not implemented yet: only aid1 is selected.

    (void)aid2; // suppress unused parameter warning
    try
    {
        DESFireISO7816Commands::selectApplication(aid1); // This code is a placeholder for now
    }
    catch (...)
    {
        resetApplicationTransactionState();
        throw;
    }

    resetApplicationTransactionState();
}

void DESFireEV2ISO7816Commands::deleteApplication(unsigned int aid)
{
    try
    {
        DESFireISO7816Commands::deleteApplication(aid);
    }
    catch (...)
    {
        resetApplicationTransactionState();
        throw;
    }

    resetApplicationTransactionState();
}

void DESFireEV2ISO7816Commands::erase()
{
    try
    {
        DESFireISO7816Commands::erase();
    }
    catch (...)
    {
        resetApplicationTransactionState();
        throw;
    }

    resetApplicationTransactionState();
}

void DESFireEV2ISO7816Commands::deleteFile(unsigned char fileno)
{
    DESFireISO7816Commands::deleteFile(fileno);

    // Deleting the Transaction MAC file disables transaction proofing (and aborts the transaction)
    if (transactionMACState_ == TransactionMACState::Active && fileno == transactionManagementFileNo_)
        resetApplicationTransactionState();
}

CommitTransactionResult DESFireEV2ISO7816Commands::commitTransaction(bool return_tmac)
{
    // EV2 / EV3 only support Transaction MAC : a TMC || TSV answer is invalid here
    return commitTransactionAndTrack(return_tmac, false);
}

CommitTransactionResult DESFireEV2ISO7816Commands::commitTransactionAndTrack(bool return_tmac, bool signatureAllowed)
{
    constexpr std::uint8_t OPTION_NONE       = 0x00U;
    constexpr std::uint8_t OPTION_RETURN_TMC = 0x01U;
    constexpr std::uint8_t STATUS_OK         = 0x00U;
    constexpr std::uint8_t STATUS_NO_CHANGES = 0x0CU;

    // Nothing is sent : the transaction stays open, CommitReaderID can still be executed
    EXCEPTION_ASSERT_WITH_LOG(!readerIDRequired_ || readerIDCommitted_, LibLogicalAccessException,
        "CommitTransaction refused : the Transaction MAC file requires CommitReaderID before CommitTransaction.");

    const ByteVector parameters{return_tmac ? OPTION_RETURN_TMC : OPTION_NONE};
    const auto response = runTransactionCommand([this, &parameters]()
        { return transmit(DF_COMMIT_TRANSACTION, parameters); });

    if (response.getSW2() == STATUS_NO_CHANGES)
    {
        // No backup file change and an empty card TMI : nothing was committed, no TMC / TMV / TSV is returned
        LOG(LogLevel::INFOS) << "CommitTransaction : no change to commit (0x0C).";
        onTransactionAborted();

        CommitTransactionResult result;
        result.noChanges = true;
        return result;
    }

    if (response.getSW2() != STATUS_OK)
    {
        onTransactionAborted(); // Unsuccessful command : the card aborts the transaction
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
            "CommitTransaction failed with status " +
                BufferHelper::getHex(ByteVector{response.getSW1(), response.getSW2()}) + ".");
    }

    // The card committed : the TMI belongs to this transaction even if its answer turns out to be malformed
    onTransactionCommitted();

    return TransactionManagement::decodeCommitTransactionResponse(response.getData(), return_tmac, signatureAllowed);
}

ByteVector DESFireEV2ISO7816Commands::commitReaderID(ByteVector readerid)
{
    constexpr std::size_t READER_ID_SIZE = 16;

    EXCEPTION_ASSERT_WITH_LOG(readerid.size() == READER_ID_SIZE,
        LibLogicalAccessException, "CommitReaderID requires exactly 16 bytes.");

    const bool tracking = transactionMACState_ == TransactionMACState::Active;

    // Only enforced with tracking : a second CommitReaderID would be rejected by the card and abort the transaction
    EXCEPTION_ASSERT_WITH_LOG(!tracking || !readerIDCommitted_, LibLogicalAccessException,
        "CommitReaderID has already been executed in this transaction.");

    const ByteVector response =
        runTransactionCommand([this, &readerid]() { return transmit(DFEV2_INS_COMMIT_READERID, readerid).getData(); });

    // Executed by the card from here on (only needed by the tracking checks)
    if (tracking)
        readerIDCommitted_ = true;

    if (!response.empty() && response.size() != READER_ID_SIZE)
    {
        onTransactionAborted(); // The host can no longer reproduce the card TMI
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "CommitReaderID returned an invalid response length.");
    }

    // CommitReaderID may be executed at any point before CommitTransaction : its update is appended in order
    if (tracking)
    {
        appendTransactionInput([&readerid, &response](DESFireTransactionMACInput &update) {
            update.appendCommitReaderID(readerid, !response.empty(), response);
        });
    }

    return response;
}

void DESFireEV2ISO7816Commands::restoreTransfer(unsigned char target_fileno, unsigned char source_fileno)
{
    ByteVector data;
    data.push_back(target_fileno);
    data.push_back(source_fileno);
    transmit(DFEV2_INS_RESTORE_TRANSFER, data);
}

ByteVector DESFireEV2ISO7816Commands::readSignature(unsigned char address)
{
    ByteVector params;
    params.push_back(address);
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    ISO7816Response r;
    if (crypto->d_sessionKey.size() > 0)
    {
        r = transmit_full(DFEV2_INS_READ_SIG, {}, params);
    }
    else
    {
        r = transmit_plain(DFEV2_INS_READ_SIG, params);
    }

    return r.getData();
}

bool DESFireEV2ISO7816Commands::performECCOriginalityCheck()
{
    ByteVector pubkey = { 0x04, 0x1D, 0xB4, 0x6C, 0x14, 0x5D, 0x0A, 0x36, 0x53, 0x9C, 0x65, 0x44,
        0xBD, 0x6D, 0x9B, 0x0A, 0xA6, 0x2F, 0xF9, 0x1E, 0xC4, 0x8C, 0xBC, 0x6A, 0xBA, 0xE3, 0x6E,
        0x00, 0x89, 0xA4, 0x6F, 0x0D, 0x08, 0xC8, 0xA7, 0x15, 0xEA, 0x40, 0xA6, 0x33, 0x13, 0xB9,
        0x2E, 0x90, 0xDD, 0xC1, 0x73, 0x02, 0x30, 0xE0, 0x45, 0x8A, 0x33, 0x27, 0x6F, 0xB7, 0x43 };
    
    ByteVector sig = readSignature(0x00);
    return SignatureHelper::verify_ecdsa_secp224r1(getDESFireChip()->getChipIdentifier(), sig, pubkey);
}

TransactionMACFileData DESFireEV2ISO7816Commands::readTransactionMacFile(unsigned char fileno)
{
    constexpr unsigned char TRANSACTION_MAC_FILE_TYPE = 0x05U;

    const auto settings = getFileSettings(fileno);

    EXCEPTION_ASSERT_WITH_LOG(settings.fileType == TRANSACTION_MAC_FILE_TYPE,
        LibLogicalAccessException, "The selected file is not a Transaction MAC file.");

    const auto mode = getEncryptionMode(settings, true);

    return TransactionManagement::decodeTransactionMAC(readData(fileno, 0U, TransactionManagement::TMAC_SIZE, mode));
}

std::uint32_t DESFireEV2ISO7816Commands::decodeTransactionMACCounter(const CommitTransactionResult &result)
{
    EXCEPTION_ASSERT_WITH_LOG(result.type == CommitTransactionResult::Type::MAC,
        LibLogicalAccessException, "Commit result does not contain a Transaction MAC counter.");

    return decodeTransactionCounter(result.mac.tmc);
}

std::uint32_t DESFireEV2ISO7816Commands::decodeTransactionCounter(const TransactionManagement::TransactionCounter &tmc)
{
    return TransactionManagement::decodeTransactionCounter(tmc);
}

void DESFireEV2ISO7816Commands::validateTransactionMACConfiguration(const ByteVector &applicationTMACKey,
                                                                    const ByteVector &uid) const
{
    EXCEPTION_ASSERT_WITH_LOG(applicationTMACKey.size() == 16,
        LibLogicalAccessException, "Standard AES TMAC requires a 16 byte application key.");

    EXCEPTION_ASSERT_WITH_LOG(uid.size() == 7,
        LibLogicalAccessException, "Standard AES TMAC requires the real 7 byte UID.");
}

void DESFireEV2ISO7816Commands::resetApplicationTransactionState() noexcept
{
    // Nothing to reset : tracking was never activated and no Transaction MAC key is held
    // (exclusion map, ReaderID requirement, TMI buffers and ReaderID state are only set while tracking is active)
    if (transactionMACState_ == TransactionMACState::Disabled && !transactionMACConfigured_)
        return;

    // Reset Transaction MAC Input tracking
    transactionMACInput_.clear();

    lastCommittedTransactionMACInput_.clear();

    // Reset Transaction MAC configuration
    transactionManagementFileNo_      = 0xFF;
    transactionMACState_              = TransactionMACState::Disabled;
    transactionInputExclusionFileMap_ = 0;

    clearTransactionMACConfiguration();

    // Reset Reader ID state
    readerIDCommitted_ = false;
    readerIDRequired_  = false;
}

void DESFireEV2ISO7816Commands::onCardCommandFailed() noexcept
{
    onTransactionAborted();

    try
    {
        if (const auto chip = getDESFireChip())
            chip->getCrypto()->invalidateAuthentication();
    }
    catch (...) // NOSONAR - noexcept failure hook : the original card failure is the one reported to the caller
    {
        // Nothing more can be done here : the caller receives the original exception
    }
}

void DESFireEV2ISO7816Commands::setTransactionReaderIDRequired(bool required)
{
    EXCEPTION_ASSERT_WITH_LOG(transactionMACState_ == TransactionMACState::Active, LibLogicalAccessException,
        "Transaction tracking must be configured before declaring the CommitReaderID requirement.");

    readerIDRequired_ = required;
}

bool DESFireEV2ISO7816Commands::isTransactionReaderIDRequired() const noexcept
{
    return readerIDRequired_;
}

bool DESFireEV2ISO7816Commands::isTransactionInputTrackingActive() const noexcept
{
    return transactionMACState_ == TransactionMACState::Active;
}

void DESFireEV2ISO7816Commands::setTransactionInputExclusionFileMap(std::uint32_t exclusionFileMap)
{
    EXCEPTION_ASSERT_WITH_LOG(transactionMACState_ == TransactionMACState::Active, LibLogicalAccessException,
        "Transaction tracking must be configured before setting the TMI exclusion file map.");

    transactionInputExclusionFileMap_ = exclusionFileMap;
}

void DESFireEV2ISO7816Commands::clearTransactionMACConfiguration() noexcept
{
    security::secureZeroBuffer(transactionMACKey_);
    transactionMACKey_.clear();
    transactionMACUID_.clear();
    transactionMACConfigured_ = false;
}

void DESFireEV2ISO7816Commands::initializeTransactionMACInputTracking(unsigned char fileNo)
{
    transactionManagementFileNo_ = fileNo;

    transactionMACInput_.clear();
    lastCommittedTransactionMACInput_.clear();

    // Requirements of a previous configuration must be declared again on a fresh configuration 
    transactionInputExclusionFileMap_ = 0;
    readerIDRequired_                 = false;

    transactionMACState_ = TransactionMACState::Active;
}

void DESFireEV2ISO7816Commands::configureTransactionMAC(const ByteVector &applicationTMACKey, const ByteVector &uid,
                                                        unsigned char transactionMACFileNo)
{
    validateTransactionMACConfiguration(applicationTMACKey, uid);

    clearTransactionMACConfiguration(); // Wipes a previous key before its buffer is reused
    transactionMACKey_        = applicationTMACKey;
    transactionMACUID_        = uid;
    transactionMACConfigured_ = true;

    initializeTransactionMACInputTracking(transactionMACFileNo);
}

bool DESFireEV2ISO7816Commands::shouldTrackTransactionInput(unsigned char fileno) const noexcept
{
    constexpr unsigned char MAX_FILE_NO = 31;

    // Independent of the mechanism : Transaction Signature alone must track the TMI too
    if (transactionMACState_ != TransactionMACState::Active || fileno == transactionManagementFileNo_)
        return false;

    // TMI exclusion file map
    const bool excluded = fileno <= MAX_FILE_NO && ((transactionInputExclusionFileMap_ >> fileno) & 0x01U) != 0;
    return !excluded;
}

bool DESFireEV2ISO7816Commands::hasCommittedTransactionMACInput() const noexcept
{
    return !lastCommittedTransactionMACInput_.empty();
}

void DESFireEV2ISO7816Commands::resetTransactionMACInput()
{
    EXCEPTION_ASSERT_WITH_LOG(transactionMACConfigured_,
        LibLogicalAccessException, "Transaction MAC has not been configured.");

    transactionMACInput_.clear();
}

ByteVector DESFireEV2ISO7816Commands::getTransactionMACInput() const
{
    return transactionMACInput_.data();
}

void DESFireEV2ISO7816Commands::onTransactionCommitted() noexcept
{
    if (transactionMACState_ != TransactionMACState::Active)
        return; // Nothing tracked : transaction management is not enabled

    // Swap instead of copy : cannot throw, and the next transaction starts with an empty TMI
    ByteVector committed;
    transactionMACInput_.swapData(committed);
    lastCommittedTransactionMACInput_.swap(committed);
    readerIDCommitted_ = false;
}

void DESFireEV2ISO7816Commands::onTransactionAborted() noexcept
{
    if (transactionMACState_ != TransactionMACState::Active)
        return; // Nothing tracked : transaction management is not enabled

    transactionMACInput_.clear();
    readerIDCommitted_ = false;
}

bool DESFireEV2ISO7816Commands::verifyTransactionMAC(const TransactionMACFileData &committed) const
{
    EXCEPTION_ASSERT_WITH_LOG(transactionMACConfigured_,
        LibLogicalAccessException, "Transaction MAC has not been configured.");

    EXCEPTION_ASSERT_WITH_LOG(hasCommittedTransactionMACInput(),
        LibLogicalAccessException, "No non-empty, successfully committed transaction input is available.");

    return DESFireTransactionMACCrypto::verifyTMV(
        transactionMACKey_, committed.tmc, transactionMACUID_,
        lastCommittedTransactionMACInput_, committed.tmv);
}

ByteVector DESFireEV2ISO7816Commands::getCardUIDWithPolicy(GetCardUIDPolicy policy)
{
    const bool allowFourByteUID = policy == GetCardUIDPolicy::DESFireEV3;
    const bool allowTenByteUID = policy == GetCardUIDPolicy::DESFireEV3 || policy == GetCardUIDPolicy::DUOX;

    const auto response = transmit_full(DFEV2_INS_GET_CARD_UID, ByteVector(), ByteVector());

    EXCEPTION_ASSERT_WITH_LOG(response.getSW2() == 0x00U,
        LibLogicalAccessException, "DESFire GetCardUID failed.");
    
    return parseGetCardUIDResponse(response.getData(), allowFourByteUID, allowTenByteUID);
}

ByteVector DESFireEV2ISO7816Commands::getCardUID()
{
    return getCardUIDWithPolicy(GetCardUIDPolicy::DESFireEV2);
}

void DESFireEV2ISO7816Commands::abortTransaction()
{
    // A failure also discards the TMI : an unsuccessful command aborts the card transaction
    // 0x0C (nothing to abort) is not raised by the result checker and ends here as a success
    runTransactionCommand([this]() { transmit(DF_INS_ABORT_TRANSACTION); });
    onTransactionAborted();
}

// Tracked data operations : the TMI update is appended only once the card executed the command successfully.
// Any failure discards the host TMI, mirroring the card which aborts its transaction.

ByteVector DESFireEV2ISO7816Commands::readData(unsigned char fileno, unsigned int offset,
                                               unsigned int length, EncryptionMode mode)
{
    return runTransactionCommand([this, fileno, offset, length, mode]() {
        ByteVector result = DESFireEV1ISO7816Commands::readData(fileno, offset, length, mode);

        trackTransactionInput(fileno, [fileno, offset, length, &result](DESFireTransactionMACInput &update) {
            update.appendReadData(fileno, offset, length, result);
        });

        return result;
    });
}

void DESFireEV2ISO7816Commands::writeData(unsigned char fileno, unsigned int offset,
                                          const ByteVector &data, EncryptionMode mode)
{
    runTransactionCommand([this, fileno, offset, &data, mode]() {
        DESFireEV1ISO7816Commands::writeData(fileno, offset, data, mode);

        trackTransactionInput(fileno, [fileno, offset, &data](DESFireTransactionMACInput &update) {
            update.appendWriteData(fileno, offset, data);
        });
    });
}

int32_t DESFireEV2ISO7816Commands::getValue(unsigned char fileno, EncryptionMode mode)
{
    return runTransactionCommand([this, fileno, mode]() {
        const int32_t value = DESFireEV1ISO7816Commands::getValue(fileno, mode);

        trackTransactionInput(fileno, [fileno, value](DESFireTransactionMACInput &update) {
            update.appendValueOperation(DF_INS_GET_VALUE, fileno, value);
        });

        return value;
    });
}

void DESFireEV2ISO7816Commands::credit(unsigned char fileno, unsigned int value, EncryptionMode mode)
{
    const std::int32_t checkedValue = checkedValueOperationValue(value); // Before anything is sent

    runTransactionCommand([this, fileno, value, mode, checkedValue]() {
        DESFireEV1ISO7816Commands::credit(fileno, value, mode);

        trackTransactionInput(fileno, [fileno, checkedValue](DESFireTransactionMACInput &update) {
            update.appendValueOperation(DF_INS_CREDIT, fileno, checkedValue);
        });
    });
}

void DESFireEV2ISO7816Commands::debit(unsigned char fileno, unsigned int value,
                                      EncryptionMode mode)
{
    const std::int32_t checkedValue = checkedValueOperationValue(value); // Before anything is sent

    runTransactionCommand([this, fileno, value, mode, checkedValue]() {
        DESFireEV1ISO7816Commands::debit(fileno, value, mode);

        trackTransactionInput(fileno, [fileno, checkedValue](DESFireTransactionMACInput &update) {
            update.appendValueOperation(DF_INS_DEBIT, fileno, checkedValue);
        });
    });
}

void DESFireEV2ISO7816Commands::limitedCredit(unsigned char fileno, int32_t value, EncryptionMode mode)
{
    (void)checkedValueOperationValue(value); // Before anything is sent

    runTransactionCommand([this, fileno, value, mode]() {
        DESFireEV1ISO7816Commands::limitedCredit(fileno, value, mode);

        trackTransactionInput(fileno, [fileno, value](DESFireTransactionMACInput &update) {
            update.appendValueOperation(DF_INS_LIMITED_CREDIT, fileno, value);
        });
    });
}

ByteVector DESFireEV2ISO7816Commands::readRecords(unsigned char fileno,
                                                  unsigned int offset,
                                                  unsigned int length,
                                                  EncryptionMode mode)
{
    // Without tracking, no extra GetFileSettings is sent (tracking is opt-in)
    if (!shouldTrackTransactionInput(fileno))
        return runTransactionCommand([this, fileno, offset, length, mode]()
            { return DESFireEV1ISO7816Commands::readRecords(fileno, offset, length, mode); });

    return runTransactionCommand([this, fileno, offset, length, mode]() {
        // The TMI needs the record size to count the returned records
        const std::uint32_t recordSize = getRecordFileRecordSize(fileno, "ReadRecords");

        ByteVector result = DESFireEV1ISO7816Commands::readRecords(fileno, offset, length, mode);

        EXCEPTION_ASSERT_WITH_LOG(result.size() % recordSize == 0,
            LibLogicalAccessException, "ReadRecords returned a partial record.");

        const auto actualCount = static_cast<std::uint32_t>(result.size() / recordSize);

        appendTransactionInput([fileno, offset, length, actualCount, recordSize, &result](DESFireTransactionMACInput &update) {
            update.appendReadRecords(fileno, offset, length, actualCount, recordSize, result);
        });

        return result;
    });
}

void DESFireEV2ISO7816Commands::writeRecord(unsigned char fileno, unsigned int offset,
                                            const ByteVector &data, EncryptionMode mode)
{
    // Without tracking, no extra GetFileSettings is sent (tracking is opt-in)
    if (!shouldTrackTransactionInput(fileno))
    {
        runTransactionCommand([this, fileno, offset, &data, mode]()
            { DESFireEV1ISO7816Commands::writeRecord(fileno, offset, data, mode); });
        return;
    }

    runTransactionCommand([this, fileno, offset, &data, mode]() {
        // The TMI needs the record size : only whole records can be represented
        const std::uint32_t recordSize = getRecordFileRecordSize(fileno, "WriteRecord");

        EXCEPTION_ASSERT_WITH_LOG(!data.empty() && data.size() % recordSize == 0,
            LibLogicalAccessException, "WriteRecord data must contain whole records of the configured size.");

        DESFireEV1ISO7816Commands::writeRecord(fileno, offset, data, mode);

        appendTransactionInput([fileno, offset, recordSize, &data](DESFireTransactionMACInput &update) {
            update.appendWriteRecord(fileno, offset, recordSize, data);
        });
    });
}

void DESFireEV2ISO7816Commands::clearRecordFile(unsigned char fileno)
{
    runTransactionCommand([this, fileno]() {
        DESFireEV1ISO7816Commands::clearRecordFile(fileno);

        trackTransactionInput(fileno, [fileno](DESFireTransactionMACInput &update) { update.appendClearRecordFile(fileno); });
    });
}

std::uint32_t DESFireEV2ISO7816Commands::getRecordFileRecordSize(unsigned char fileno, const char *operation)
{
    constexpr unsigned char LINEAR_RECORD_FILE = 0x03;
    constexpr unsigned char CYCLIC_RECORD_FILE = 0x04;

    const auto settings = getFileSettings(fileno);

    EXCEPTION_ASSERT_WITH_LOG(settings.fileType == LINEAR_RECORD_FILE || settings.fileType == CYCLIC_RECORD_FILE,
        LibLogicalAccessException, std::string(operation) + " requires a record file.");

    const std::uint32_t recordSize = decodeU24(settings.getRecordFile().recordSize);

    EXCEPTION_ASSERT_WITH_LOG(recordSize != 0, LibLogicalAccessException, "Record file has an invalid record size.");

    return recordSize;
}
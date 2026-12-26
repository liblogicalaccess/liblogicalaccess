/**
 * \file desfireev1iso7816commands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief DESFireEV1 ISO7816 commands.
 */

#include <sstream>
#include <algorithm>
#include <cstddef>
#include <iterator>

#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2commands.hpp>
#include <openssl/rand.h>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <chrono>
#include <thread>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/aes_symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/aes_initialization_vector.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/crypto/des_symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/des_initialization_vector.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1location.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/plugins/cards/samav/samcommands.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/myexception.hpp>
#include <cassert>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/services/aes_crypto_service.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>

namespace logicalaccess
{

namespace
{

/**
 * \brief Store an unsigned 24-bit value in a three-byte little endian field.
 *
 * \param destination Destination buffer (exactly 3 bytes).
 * \param value Value to encode (0x000000 to 0xFFFFFF).
 */
void writeUInt24LE(unsigned char (&destination)[3], const std::uint32_t value)
{
    destination[0] = static_cast<unsigned char>(value & 0xFFU);
    destination[1] = static_cast<unsigned char>((value >> 8U) & 0xFFU);
    destination[2] = static_cast<unsigned char>((value >> 16U) & 0xFFU);
}

}

DESFireEV1ISO7816Commands::DESFireEV1ISO7816Commands()
    : DESFireISO7816Commands(CMD_DESFIREEV1ISO7816)
{
}

DESFireEV1ISO7816Commands::DESFireEV1ISO7816Commands(std::string ct)
    : DESFireISO7816Commands(ct)
{
}

DESFireEV1ISO7816Commands::~DESFireEV1ISO7816Commands() {}

unsigned int DESFireEV1ISO7816Commands::getFreeMem()
{
    unsigned int freemem = 0;

    ByteVector r = transmit(DFEV1_INS_FREE_MEM).getData();

    if (r.size() == 3)
    {
        freemem = (r[2] << 16) | (r[1] << 8) | r[0];
    }

    return freemem;
}

std::vector<DFName> DESFireEV1ISO7816Commands::getDFNames()
{
    std::vector<DFName> dfnames;

    // One application per frame
    for (const ByteVector &frame : transmit_frames(DFEV1_INS_GET_DF_NAMES))
    {
        if (frame.empty())
            continue;

        DFName dfname;
        memset(&dfname, 0x00, sizeof(dfname));
        // The name is a string: keep the final zero.
        EXCEPTION_ASSERT_WITH_LOG(frame.size() >= 5 &&
                                      frame.size() - 5 < sizeof(dfname.DF_Name),
                                  LibLogicalAccessException, "Invalid DF name length.");
        dfname.AID =
            DESFireLocation::convertAidToUInt(ByteVector(frame.begin(), frame.begin() + 3));
        dfname.FID = static_cast<unsigned short>((frame[4] << 8) | frame[3]);
        std::copy(frame.begin() + 5, frame.end(), dfname.DF_Name);
        dfnames.push_back(dfname);
    }

    return dfnames;
}

std::vector<unsigned short> DESFireEV1ISO7816Commands::getISOFileIDs()
{
    std::vector<unsigned short> fileids;
    ByteVector fullr;

    for (const ByteVector &frame : transmit_frames(DFEV1_INS_GET_ISO_FILE_IDS))
        fullr.insert(fullr.end(), frame.begin(), frame.end());

    for (size_t i = 0; i + 1 < fullr.size(); i += 2)
    {
        unsigned short fid = static_cast<unsigned short>((fullr[i + 1] << 8) | fullr[i]);
        fileids.push_back(fid);
    }

    return fileids;
}

void DESFireEV1ISO7816Commands::createApplication(
    unsigned int aid, DESFireKeySettings settings, unsigned char maxNbKeys,
    DESFireKeyType cryptoMethod, FidSupport fidSupported, unsigned short isoFID,
    ByteVector isoDFName)
{
    ByteVector command;
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    DESFireLocation::convertUIntToAid(aid, command);
    command.push_back(static_cast<unsigned char>(settings));
    command.push_back(
        static_cast<unsigned char>((maxNbKeys & 0x0f) | fidSupported | cryptoMethod));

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
    crypto->createApplication(aid, 1, maxNbKeys, cryptoMethod);
}

void DESFireEV1ISO7816Commands::getKeySettings(DESFireKeySettings &settings,
                                               unsigned char &maxNbKeys,
                                               DESFireKeyType &keyType)
{
    ByteVector r = transmit(DF_INS_GET_KEY_SETTINGS).getData();

    if (r.size() == 0)
        THROW_EXCEPTION_WITH_LOG(std::runtime_error,
                                 "getKeySettings did not return proper informations");

    settings  = static_cast<DESFireKeySettings>(r[0]);
    maxNbKeys = r[1] & 0x0F;

    if ((r[1] & DF_KEY_3K3DES) == DF_KEY_3K3DES)
    {
        keyType = DF_KEY_3K3DES;
    }
    else if ((r[1] & DF_KEY_AES) == DF_KEY_AES)
    {
        keyType = DF_KEY_AES;
    }
    else
    {
        keyType = DF_KEY_DES;
    }
}

ByteVector DESFireEV1ISO7816Commands::getCardUID()
{
    ByteVector result = transmit_nomacv(DFEV1_INS_GET_CARD_UID).getData();
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    crypto->initBuf();
    crypto->appendDecipherData(result);
    return crypto->desfireDecrypt(7);
}

void DESFireEV1ISO7816Commands::createStdDataFile(unsigned char fileno,
                                                  EncryptionMode comSettings,
                                                  const DESFireAccessRights &accessRights,
                                                  unsigned int fileSize,
                                                  unsigned short isoFID)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(fileno));
    if (isoFID != 0)
    {
        command.push_back(static_cast<unsigned char>(isoFID & 0xff));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned short>(isoFID & 0xff00) >> 8));
    }
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    command.push_back(static_cast<unsigned char>(fileSize & 0xff));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned short>(fileSize & 0xff00) >> 8));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned int>(fileSize & 0xff0000) >> 16));

    transmit(DF_INS_CREATE_STD_DATA_FILE, command);
}

void DESFireEV1ISO7816Commands::createBackupFile(unsigned char fileno,
                                                 EncryptionMode comSettings,
                                                 const DESFireAccessRights &accessRights,
                                                 unsigned int fileSize,
                                                 unsigned short isoFID)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(fileno));
    if (isoFID != 0)
    {
        command.push_back(static_cast<unsigned char>(isoFID & 0xff));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned short>(isoFID & 0xff00) >> 8));
    }
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    command.push_back(static_cast<unsigned char>(fileSize & 0xff));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned short>(fileSize & 0xff00) >> 8));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned int>(fileSize & 0xff0000) >> 16));

    transmit(DF_INS_CREATE_BACKUP_DATA_FILE, command);
}

void DESFireEV1ISO7816Commands::createLinearRecordFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, unsigned int fileSize,
    unsigned int maxNumberOfRecords, unsigned short isoFID)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(fileno));
    if (isoFID != 0)
    {
        command.push_back(static_cast<unsigned char>(isoFID & 0xff));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned short>(isoFID & 0xff00) >> 8));
    }
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    command.push_back(static_cast<unsigned char>(fileSize & 0xff));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned short>(fileSize & 0xff00) >> 8));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned int>(fileSize & 0xff0000) >> 16));
    command.push_back(static_cast<unsigned char>(maxNumberOfRecords & 0xff));
    command.push_back(static_cast<unsigned char>(
        static_cast<unsigned short>(maxNumberOfRecords & 0xff00) >> 8));
    command.push_back(static_cast<unsigned char>(
        static_cast<unsigned int>(maxNumberOfRecords & 0xff0000) >> 16));

    transmit(DF_INS_CREATE_LINEAR_RECORD_FILE, command);
}

void DESFireEV1ISO7816Commands::createCyclicRecordFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, unsigned int fileSize,
    unsigned int maxNumberOfRecords, unsigned short isoFID)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(fileno));
    if (isoFID != 0)
    {
        command.push_back(static_cast<unsigned char>(isoFID & 0xff));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned short>(isoFID & 0xff00) >> 8));
    }
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    command.push_back(static_cast<unsigned char>(fileSize & 0xff));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned short>(fileSize & 0xff00) >> 8));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned int>(fileSize & 0xff0000) >> 16));
    command.push_back(static_cast<unsigned char>(maxNumberOfRecords & 0xff));
    command.push_back(static_cast<unsigned char>(
        static_cast<unsigned short>(maxNumberOfRecords & 0xff00) >> 8));
    command.push_back(static_cast<unsigned char>(
        static_cast<unsigned int>(maxNumberOfRecords & 0xff0000) >> 16));

    transmit(DF_INS_CREATE_CYCLIC_RECORD_FILE, command);
}

void DESFireEV1ISO7816Commands::authenticate(unsigned char keyno,
                                             std::shared_ptr<DESFireKey> key)
{
    if (!key)
    {
        key = DESFireCrypto::getDefaultKey(DF_KEY_DES);
    }

    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    crypto->setKey(crypto->d_currentAid, 0, keyno, key);

    EXCEPTION_ASSERT_WITH_LOG(key->getKeyStorage(), LibLogicalAccessException,
                              "Authentication requires a key storage.");
    auto capability = std::dynamic_pointer_cast<DESFireKeyAuthentication>(key->getKeyStorage());
    const auto nativeMode = key->getKeyType() == DF_KEY_DES ? DESFireAuthenticationMode::Legacy
                            : key->getKeyType() == DF_KEY_3K3DES ? DESFireAuthenticationMode::EV1NativeISO
                            : DESFireAuthenticationMode::EV1NativeAES;
    if ((!capability || !capability->supportsAuthentication(nativeMode)) &&
        key->getKeyStorage()->getType() != KST_COMPUTER_MEMORY &&
        key->getKeyStorage()->getType() != KST_SAM)
    {
        iso_authenticate(keyno, key);
    }
    else
    {
        switch (key->getKeyType())
        {
        case DF_KEY_DES: DESFireISO7816Commands::authenticate(keyno, key);
            break;
        case DF_KEY_3K3DES:
            authenticateISO(keyno, DF_ALG_3K3DES);
            break;
        case DF_KEY_AES:
            authenticateAES(keyno);
            break;
        default:
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                      "Unsupported key type for EV1 authentication.");
        }
    }
    onAuthenticated();
}

void DESFireEV1ISO7816Commands::iso_authenticate(unsigned char keyno, std::shared_ptr<DESFireKey> key)
{
    if (!key)
    {
        key = DESFireCrypto::getDefaultKey(DF_KEY_DES);
    }

    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    crypto->setKey(crypto->d_currentAid, 0, keyno, key);

    bool isMasterKey = (crypto->d_currentAid == 0 && keyno == 0);
    const auto algorithm = key->getKeyType() == DF_KEY_DES ? DF_ALG_2K3DES
                           : key->getKeyType() == DF_KEY_3K3DES ? DF_ALG_3K3DES
                           : DF_ALG_AES;
    DESFireAuthenticationOptions options;
    options.algorithm = algorithm;
    options.isPiccMasterKey = isMasterKey;
    if (authenticateWithKeyStorage(
            DESFireAuthenticationMode::ISO7816, keyno, key, {}, getISO7816Commands(),
            options))
    {
        onAuthenticated();
        return;
    }

    const auto aesKey = key->getKeyType() == DF_KEY_AES
                            ? bindKeyStorage(key, getKeyStorageContextProvider())
                            : key;
    if (aesKey->getKeyStorage()->supportsAES() && key->getKeyType() == DF_KEY_AES)
    {
        aes_iso_authenticate(aesKey, isMasterKey, keyno);
    }
    else
    {
        switch (key->getKeyType())
        {
        case DF_KEY_DES:
            picc_iso_authenticate(key, DF_ALG_2K3DES, isMasterKey, keyno);
            break;
        case DF_KEY_3K3DES:
            picc_iso_authenticate(key, DF_ALG_3K3DES, isMasterKey, keyno);
            break;
        case DF_KEY_AES:
            picc_iso_authenticate(key, DF_ALG_AES, isMasterKey, keyno);
            break;
        default:
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                      "Unsupported key type for ISO authentication.");
        }
    }
    onAuthenticated();
}

void DESFireEV1ISO7816Commands::picc_iso_authenticate(std::shared_ptr<DESFireKey> currentKey,
                                                 DESFireISOAlgorithm algorithm,
                                                 bool isMasterCardKey,
                                                 unsigned char keyno)
{
    unsigned char le;
    std::shared_ptr<DESFireKey> key = std::make_shared<DESFireKey>(*currentKey);
    std::shared_ptr<openssl::SymmetricCipher> cipher;
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    auto diversify = getKeyInformations(key, keyno);

    ByteVector keydiv;
    security::SecureZeroGuard keydivGuard{&keydiv};
    crypto->getKey(key, diversify, keydiv);

    if (algorithm == DF_ALG_2K3DES)
    {
        le = 8;
        cipher.reset(new openssl::DESCipher());
    }
    else if (algorithm == DF_ALG_3K3DES)
    {
        le = 16;
        cipher.reset(new openssl::DESCipher());
    }
    else
    {
        le     = 16;
        cipher = std::make_shared<openssl::AESCipher>();
    }
    std::shared_ptr<openssl::SymmetricKey> isokey;
    std::shared_ptr<openssl::InitializationVector> iv;

    if (std::dynamic_pointer_cast<openssl::AESCipher>(cipher) != nullptr)
    {
        isokey.reset(new openssl::AESSymmetricKey(
            openssl::AESSymmetricKey::createFromData(keydiv)));
        iv.reset(new openssl::AESInitializationVector(
            openssl::AESInitializationVector::createNull()));
    }
    else
    {
        isokey.reset(new openssl::DESSymmetricKey(
            openssl::DESSymmetricKey::createFromData(keydiv)));
        iv.reset(new openssl::DESInitializationVector(
            openssl::DESInitializationVector::createNull()));
    }

    auto iso7816cmd   = getISO7816Commands();
    ByteVector RPICC1 = iso7816cmd->getChallenge(le);
    EXCEPTION_ASSERT_WITH_LOG(RPICC1.size() == le, LibLogicalAccessException,
                              "Invalid ISO authentication challenge length.");

    ByteVector RPCD1;
    RPCD1.resize(le);

    EXCEPTION_ASSERT_WITH_LOG(RAND_status() == 1, LibLogicalAccessException,
                              "Insufficient enthropy source");
    if (RAND_bytes(&RPCD1[0], static_cast<int>(RPCD1.size())) != 1)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Cannot retrieve cryptographically strong bytes");
    }
    ByteVector makecrypt1;
    makecrypt1.insert(makecrypt1.end(), RPCD1.begin(), RPCD1.end());
    makecrypt1.insert(makecrypt1.end(), RPICC1.begin(), RPICC1.end());
    ByteVector cryptogram;
    cipher->cipher(makecrypt1, cryptogram, *isokey.get(), *iv.get(), false);
    if (std::dynamic_pointer_cast<openssl::AESCipher>(cipher))
    {
        iv.reset(new openssl::AESInitializationVector(
            openssl::AESInitializationVector::createFromData(
                ByteVector(cryptogram.end() - iv->data().size(), cryptogram.end()))));
    }
    else
    {
        iv.reset(new openssl::DESInitializationVector(
            openssl::DESInitializationVector::createFromData(
                ByteVector(cryptogram.end() - iv->data().size(), cryptogram.end()))));
    }
    iso7816cmd->externalAuthenticate(algorithm, isMasterCardKey, keyno, cryptogram);

    ByteVector RPCD2;
    RPCD2.resize(le);

    EXCEPTION_ASSERT_WITH_LOG(RAND_status() == 1, LibLogicalAccessException,
                              "Insufficient enthropy source");
    if (RAND_bytes(&RPCD2[0], static_cast<int>(RPCD2.size())) != 1)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Cannot retrieve cryptographically strong bytes");
    }
    cryptogram = iso7816cmd->internalAuthenticate(algorithm, isMasterCardKey, keyno,
                                                  RPCD2, 2 * le);

    if (cryptogram.size() < 1)
        THROW_EXCEPTION_WITH_LOG(CardException, "iso_authenticate wrong internal data.");

    ByteVector response;
    cipher->decipher(cryptogram, response, *isokey.get(), *iv.get(), false);
    EXCEPTION_ASSERT_WITH_LOG(response.size() == 2 * static_cast<size_t>(le), LibLogicalAccessException,
                              "Invalid ISO authentication response length.");

    ByteVector RPICC2 = ByteVector(response.begin(), response.begin() + le);
    ByteVector RPCD2a = ByteVector(response.begin() + le, response.end());

    EXCEPTION_ASSERT_WITH_LOG(RPCD2 == RPCD2a, CardException,
                              "Integrity error : host part of mutual authentication");

    crypto->d_currentKeyNo = keyno;

    crypto->d_sessionKey.clear();
    crypto->d_auth_method = CM_EV1_ISO;
    if (algorithm == DF_ALG_2K3DES)
    {
        if (ByteVector(keydiv.begin(), keydiv.begin() + 8) ==
            ByteVector(keydiv.begin() + 8, keydiv.begin() + 8 + 8))
        {
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin(),
                                        RPCD1.begin() + 4);
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin(),
                                        RPICC2.begin() + 4);
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin(),
                                        RPCD1.begin() + 4);
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin(),
                                        RPICC2.begin() + 4);
        }
        else
        {
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin(),
                                        RPCD1.begin() + 4);
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin(),
                                        RPICC2.begin() + 4);
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin() + 4,
                                        RPCD1.begin() + 8);
            crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin() + 4,
                                        RPICC2.begin() + 8);
        }

        crypto->d_cipher.reset(new openssl::DESCipher());
        crypto->d_authkey  = keydiv;
        crypto->d_mac_size = 8;
    }
    else if (algorithm == DF_ALG_3K3DES)
    {
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin(),
                                    RPCD1.begin() + 4);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin(),
                                    RPICC2.begin() + 4);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin() + 6,
                                    RPCD1.begin() + 10);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin() + 6,
                                    RPICC2.begin() + 10);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin() + 12,
                                    RPCD1.begin() + 16);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin() + 12,
                                    RPICC2.begin() + 16);

        crypto->d_cipher.reset(new openssl::DESCipher());
        crypto->d_authkey  = keydiv;
        crypto->d_mac_size = 8;
    }
    else
    {
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin(),
                                    RPCD1.begin() + 4);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin(),
                                    RPICC2.begin() + 4);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin() + 12,
                                    RPCD1.begin() + 16);
        crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin() + 12,
                                    RPICC2.begin() + 16);

        crypto->d_cipher.reset(new openssl::AESCipher());
        crypto->d_authkey  = keydiv;
        crypto->d_mac_size = 8;
    }

    crypto->d_lastIV.clear();
    crypto->d_lastIV.resize(crypto->d_cipher->getBlockSize(), 0x00);

    onAuthenticated();
}

void DESFireEV1ISO7816Commands::authenticateISO(unsigned char keyno,
                                                DESFireISOAlgorithm algorithm)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    crypto->d_auth_method                 = CM_LEGACY; // To prevent CMAC checking

    unsigned char random_len;
    if (algorithm == DF_ALG_2K3DES)
    {
        random_len = 8;
    }
    else
    {
        random_len = 16;
    }

    std::shared_ptr<DESFireKey> currentkey = crypto->getKey(0, keyno);
    const DESFireKeyAuthentication::Exchange exchange =
        [this](std::uint8_t instruction, const ByteVector &data) {
            return transmit_plain(instruction, data);
        };
    DESFireAuthenticationOptions options;
    options.algorithm = algorithm;
    if (authenticateWithKeyStorage(
            DESFireAuthenticationMode::EV1NativeISO, keyno, currentkey, exchange, nullptr,
            options))
        return;

    ByteVector diversify = getKeyDiversificationInput(currentkey, keyno);

    ISO7816Response result = exchange(DFEV1_INS_AUTHENTICATE_ISO, {keyno});
    EXCEPTION_ASSERT_WITH_LOG(result.getSW2() == DF_INS_ADDITIONAL_FRAME,
                              LibLogicalAccessException,
                              "No additional frame for ISO authentication.");
    ByteVector response = crypto->iso_authenticate_PICC1(
        keyno, diversify, result.getData(), random_len);
    result = exchange(DF_INS_ADDITIONAL_FRAME, response);
    EXCEPTION_ASSERT_WITH_LOG(result.getData().size() >= random_len,
                              LibLogicalAccessException,
                              "ISO Authentication P2 failed: wrong length.");
    crypto->iso_authenticate_PICC2(keyno, result.getData(), random_len);
}

void DESFireEV1ISO7816Commands::authenticateAES(unsigned char keyno)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    crypto->d_auth_method                 = CM_LEGACY; // To prevent CMAC checking

    std::shared_ptr<DESFireKey> key = crypto->getKey(0, keyno);

    const DESFireKeyAuthentication::Exchange exchange =
        [this](std::uint8_t instruction, const ByteVector &data) {
            return transmit_plain(instruction, data);
        };
    if (authenticateWithKeyStorage(
            DESFireAuthenticationMode::EV1NativeAES, keyno, key, exchange, nullptr))
    {
        onAuthenticated();
        return;
    }

    auto diversify = getKeyInformations(key, keyno);
    const auto operationKey = prepareAESAuthenticationKey(key, diversify);
    auto result = exchange(DFEV1_INS_AUTHENTICATE_AES, {keyno});
    EXCEPTION_ASSERT_WITH_LOG(result.getSW2() == DF_INS_ADDITIONAL_FRAME,
                              LibLogicalAccessException,
                              "No additional frame for ISO authentication.");

    ByteVector response = crypto->aes_authenticate_PICC1_GENERIC(
        keyno, operationKey, result.getData());
    result = exchange(DF_INS_ADDITIONAL_FRAME, response);
    crypto->aes_authenticate_PICC2_GENERIC(keyno, operationKey, result.getData());

    
    authenticate_crypto_finalize(key, CryptoMethod::CM_EV1);
    onAuthenticated();
}

ISO7816Response DESFireEV1ISO7816Commands::handleReadCmd(unsigned char cmd,
                                                         const ByteVector &data,
                                                         EncryptionMode /*mode*/)
{
    // EV1 always add MAC even in plain...
    return transmit_nomacv(cmd, data);
}

ByteVector DESFireEV1ISO7816Commands::handleReadData(unsigned char err,
                                                     const ByteVector &firstMsg,
                                                     unsigned int length,
                                                     EncryptionMode mode)
{
    ByteVector ret, data;
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    if ((err == DF_INS_ADDITIONAL_FRAME || err == 0x00))
    {
        if (mode == CM_ENCRYPT)
        {
            crypto->initBuf();
            crypto->appendDecipherData(firstMsg);
        }
        else
        {
            ret = data = firstMsg;
            crypto->initBuf();
        }
    }

    while (err == DF_INS_ADDITIONAL_FRAME)
    {
        auto result = transmit_plain(DF_INS_ADDITIONAL_FRAME);
        err         = result.getSW2();
        if (mode == CM_ENCRYPT)
        {
            crypto->appendDecipherData(result.getData());
        }
        else
        {
            ret.insert(ret.end(), result.getData().begin(), result.getData().end());
        }
    }

    switch (mode)
    {
    case CM_PLAIN:
    {
        if (crypto->d_auth_method != CM_LEGACY)
        {
            if (!crypto->verifyMAC(true, ret))
            {
                THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                         "MAC data doesn't match.");
            }
            ret.resize(ret.size() - crypto->d_mac_size);
        }
    }
    break;

    case CM_MAC:
    {
        if (!crypto->verifyMAC(true, ret))
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "MAC data doesn't match.");
        }
        ret.resize(ret.size() - crypto->d_mac_size);
    }
    break;
    case CM_ENCRYPT:
    {
        ret = crypto->desfireDecrypt(length);
    }
    break;
    case CM_UNKNOWN:
    {
    }
    break;
    }

    return ret;
}

void DESFireEV1ISO7816Commands::handleWriteData(unsigned char cmd,
                                                const ByteVector &parameters,
                                                const ByteVector &data,
                                                EncryptionMode mode)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    if (crypto->d_auth_method == CM_LEGACY)
        return DESFireISO7816Commands::handleWriteData(cmd, parameters, data, mode);

    crypto->initBuf();

    size_t DESFIRE_EV1_CLEAR_DATA_LENGTH_CHUNK = (DESFIREEV1_CLEAR_DATA_LENGTH_CHUNK - 8);

    ByteVector cmdBuffer;
    cmdBuffer.insert(cmdBuffer.end(), parameters.begin(), parameters.end());

    switch (mode)
    {
    case CM_PLAIN:
    {
        // Always calcul a MAC even if not used
        ByteVector apdu_command;
        apdu_command.push_back(cmd);
        apdu_command.insert(apdu_command.end(), parameters.begin(), parameters.end());
        apdu_command.insert(apdu_command.end(), data.begin(), data.end());
        crypto->generateMAC(cmd, apdu_command);

        cmdBuffer.insert(cmdBuffer.end(), data.begin(), data.end());
    }
    break;

    case CM_MAC:
    {
        ByteVector gdata;
        gdata.push_back(cmd);
        gdata.insert(gdata.end(), parameters.begin(), parameters.end());
        gdata.insert(gdata.end(), data.begin(), data.end());
        auto mac = crypto->generateMAC(cmd, gdata);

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
    ISO7816Response result;
    do
    {
        // Send the data little by little
        size_t pkSize =
            ((cmdBuffer.size() - pos) >= (DESFIRE_EV1_CLEAR_DATA_LENGTH_CHUNK))
                ? (DESFIRE_EV1_CLEAR_DATA_LENGTH_CHUNK)
                : (cmdBuffer.size() - pos);

        auto command =
            ByteVector(cmdBuffer.begin() + pos, cmdBuffer.begin() + pos + pkSize);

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

    if (result.getData().size() > 0)
    {
        if (!crypto->verifyMAC(true, result.getData()))
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "MAC verification failed.");
        }
    }
}

ByteVector DESFireEV1ISO7816Commands::readData(unsigned char fileno, unsigned int offset,
                                               unsigned int length, EncryptionMode mode)
{
    ByteVector command(7), ret;
    ISO7816Response result = ISO7816Response();

    command[0] = static_cast<unsigned char>(fileno);

    if (length == 0)
    {
        while (ret.size() == 0 || (result.getSW1() == 0x90 && result.getSW2() == 0xAF))
        {
            result = ISO7816Response(handleReadCmd(DF_INS_READ_DATA, command, mode));
            ByteVector data = handleReadData(result.getSW2(), result.getData(), 0, mode);
            ret.insert(ret.end(), data.begin(), data.end());
        }
    }
    else
    {
        // Currently we have some problems to read more than 253 bytes with an Omnikey
        // Reader.
        // So the read command is separated to some commands, 8 bytes aligned.

        for (size_t i = 0; i < length; i += 248)
        {
            size_t trunloffset = offset + i;
            size_t trunklength = ((length - i) > 248) ? 248 : (length - i);
            memcpy(&command[1], &trunloffset, 3);
            memcpy(&command[4], &trunklength, 3);

            result = ISO7816Response(handleReadCmd(DF_INS_READ_DATA, command, mode));
            result = ISO7816Response(
                handleReadData(result.getSW2(), result.getData(),
                               static_cast<unsigned int>(trunklength), mode),
                0x90, 0);


            ret.insert(ret.end(), result.getData().begin(), result.getData().end());
        }
    }
    return ret;
}

ByteVector DESFireEV1ISO7816Commands::readRecords(unsigned char fileno, unsigned int offset,
                                                  unsigned int length, EncryptionMode mode)
{
    ByteVector command(7);

    command[0] = fileno;

    unsigned char encoded[3];

    writeUInt24LE(encoded, offset);
    std::copy(std::begin(encoded), std::end(encoded), command.begin() + 1);

    writeUInt24LE(encoded, length);
    std::copy(std::begin(encoded), std::end(encoded), command.begin() + 4);

    auto result = handleReadCmd(DF_INS_READ_RECORDS, command, mode);

    return handleReadData(result.getSW2(), result.getData(), 0, mode);
}

void DESFireEV1ISO7816Commands::changeFileSettings(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, bool plain)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);

    ByteVector param;
    param.push_back(static_cast<unsigned char>(fileno));

    if (crypto->d_auth_method == CM_LEGACY || plain)
    {
        if (!plain)
        {
            param.insert(param.begin(), DF_INS_CHANGE_FILE_SETTINGS);
            crypto->initBuf();
            command = crypto->desfireEncrypt(command, param);
        }
        command.insert(command.begin(), param.begin(), param.end());
        transmit_plain(DF_INS_CHANGE_FILE_SETTINGS, command);
    }
    else
    {
        transmit_full(DF_INS_CHANGE_FILE_SETTINGS, command, param).getData();
    }
}

void DESFireEV1ISO7816Commands::changeKeySettings(DESFireKeySettings settings)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    ByteVector command(1);
    command[0] = static_cast<unsigned char>(settings);

    if (crypto->d_auth_method == CM_LEGACY)
    {
        ByteVector param(1);
        param[0] = DF_INS_CHANGE_KEY_SETTINGS;
        crypto->initBuf();
        ByteVector cryptogram = crypto->desfireEncrypt(command, param);
        transmit_plain(DF_INS_CHANGE_KEY_SETTINGS, cryptogram);
    }
    else
    {
        transmit_full(DF_INS_CHANGE_KEY_SETTINGS, command).getData();
    }
}

void DESFireEV1ISO7816Commands::changeKey(unsigned char keyno,
                                          std::shared_ptr<DESFireKey> newkey)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    std::shared_ptr<DESFireKey> key       = std::make_shared<DESFireKey>(*newkey);
    auto oldkey                           = crypto->getKey(0, keyno);

    bool samChangeKey = checkChangeKeySAMKeyStorage(keyno, oldkey, key);

    unsigned char keynobyte = keyno;
    if (keyno == 0 && crypto->d_currentAid == 0)
    {
        keynobyte |= key->getKeyType();
    }

    ByteVector cryptogram;
    if (samChangeKey)
    {
        cryptogram = getChangeKeySAMCryptogram(keyno, key);
    }
    else
    {
        const auto oldKeyDiversify = prepareChangeKey(oldkey, keyno);
        const auto newKeyDiversify = prepareChangeKey(key, keyno);
        cryptogram =
            crypto->changeKey_PICC(keynobyte, oldKeyDiversify, key, newKeyDiversify);
    }

    ByteVector data;
    data.push_back(keynobyte);
    data.insert(data.end(), cryptogram.begin(), cryptogram.end());
    if (crypto->d_auth_method == CM_LEGACY)
    {
        transmit_plain(DF_INS_CHANGE_KEY, data);
    }
    else
    {
        ByteVector dd = transmit_plain(DF_INS_CHANGE_KEY, data).getData();
        // Don't check CMAC if master key on EV1.
        if (dd.size() > 0 && ((crypto->d_auth_method & CM_EV1) != CM_EV1 || keyno != 0))
        {
            if (!crypto->verifyMAC(true, dd))
            {
                THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                        "MAC verification failed.");
            }
        }
    }
    crypto->setKey(crypto->d_currentAid, 0, keyno, newkey);
}

DESFireCommands::DESFireCardVersion DESFireEV1ISO7816Commands::getVersion()
{
    constexpr std::size_t VERSION_FRAME_SIZE       = 7;
    constexpr std::size_t MANUFACTURING_FRAME_SIZE = 14;

    DESFireCardVersion dataVersion{};
    ByteVector allresult;

    const std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    const auto parseVersionFrame = [VERSION_FRAME_SIZE](DESFireVersionInfo &version, const ByteVector &data)
    {
        if (data.size() < VERSION_FRAME_SIZE)
            return false;

        version.vendor       = data[0];
        version.type         = data[1];
        version.subtype      = data[2];
        version.majorVersion = data[3];
        version.minorVersion = data[4];
        version.storageSize  = data[5];
        version.protocol     = data[6];

        return true;
    };

    const auto validateAndAccumulate = [&allresult](const auto &result, std::size_t minimumSize,
                                                    unsigned char expectedSW2) -> bool
    {
        if (result.getData().size() < minimumSize || result.getSW2() != expectedSW2)
            return false;

        allresult.insert(allresult.end(), result.getData().begin(), result.getData().end());

        return true;
    };

    auto result = transmit_nomacv(DF_INS_GET_VERSION);

    if (!validateAndAccumulate(result, VERSION_FRAME_SIZE, DF_INS_ADDITIONAL_FRAME) ||
        !parseVersionFrame(dataVersion.hardware, result.getData()))
    {
        return dataVersion;
    }

    result = transmit_plain(DF_INS_ADDITIONAL_FRAME);

    if (!validateAndAccumulate(result, VERSION_FRAME_SIZE, DF_INS_ADDITIONAL_FRAME) ||
        !parseVersionFrame(dataVersion.software, result.getData()))
    {
        return dataVersion;
    }

    result = transmit_plain(DF_INS_ADDITIONAL_FRAME);

    if (!validateAndAccumulate(result, MANUFACTURING_FRAME_SIZE, 0x00))
        return dataVersion;

    ByteVector manufacturingData = result.getData();

    // The identifier has its format and its length before it, if it isn't a 7-byte one.
    constexpr std::size_t LONG_UID_SIZE                 = 10;
    constexpr std::size_t LONG_MANUFACTURING_FRAME_SIZE = 19;
    if (manufacturingData.size() >= LONG_MANUFACTURING_FRAME_SIZE && manufacturingData[1] == LONG_UID_SIZE)
    {
        const auto uid = manufacturingData.begin() + 2;
        dataVersion.manufacturing.uid.assign(uid, uid + LONG_UID_SIZE);
        // Then the rest is as after a 7-byte one
        manufacturingData.erase(manufacturingData.begin(), manufacturingData.begin() + 5);
    }
    else
        dataVersion.manufacturing.uid.assign(manufacturingData.begin(), manufacturingData.begin() + 7);

    dataVersion.manufacturing.batchNo.assign(manufacturingData.begin() + 7, manufacturingData.begin() + 12);
    dataVersion.manufacturing.cwProd = manufacturingData[12];
    dataVersion.manufacturing.yearProd = manufacturingData[13];

    if (crypto->d_auth_method != CM_LEGACY && !crypto->verifyMAC(true, allresult))
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "MAC verification failed.");

    return dataVersion;
}

std::vector<unsigned int> DESFireEV1ISO7816Commands::getApplicationIDs()
{
    std::vector<unsigned int> aids;
    ByteVector data;

    for (const ByteVector &frame : transmit_frames(DF_INS_GET_APPLICATION_IDS))
        data.insert(data.end(), frame.begin(), frame.end());

    for (size_t i = 0; i + 3 <= data.size(); i += 3)
    {
        const ByteVector aid(data.begin() + i, data.begin() + i + 3);
        aids.push_back(DESFireLocation::convertAidToUInt(aid));
    }

    return aids;
}

ByteVector DESFireEV1ISO7816Commands::getFileIDs()
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    return transmit(DF_INS_GET_FILE_IDS).getData();
}

int32_t DESFireEV1ISO7816Commands::getValue(unsigned char fileno, EncryptionMode mode)
{
    ByteVector command;
    command.push_back(fileno);

    auto result = handleReadCmd(DF_INS_GET_VALUE, command, mode);
    auto data   = handleReadData(result.getSW2(), result.getData(), 4, mode);

    if (data.size() >= 4)
    {
        size_t offset = 0;
        return BufferHelper::getInt32(data, offset);
    }
    THROW_EXCEPTION_WITH_LOG(
        LibLogicalAccessException,
        "DESFireEV1ISO7816Commands getValue did not return enough data");
}

void DESFireEV1ISO7816Commands::setConfiguration(bool formatCardEnabled,
                                                 bool randomIdEnabled)
{
    ByteVector command(1);
    command[0] = ((formatCardEnabled) ? 0x00 : 0x01) | ((randomIdEnabled) ? 0x02 : 0x00);

    ByteVector param;
    param.push_back(0x00); // PICC App key config
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

void DESFireEV1ISO7816Commands::setConfiguration(std::shared_ptr<DESFireKey> defaultKey)
{
    if (defaultKey->getLength() < 24)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The default key length must be 24-byte long.");
    }
    ByteVector command = defaultKey->getData();
    command.resize(25);
    command[24] = defaultKey->getKeyVersion();

    ByteVector param;
    param.push_back(0x01); // Default keys Update
    transmit_full(DFEV1_INS_SET_CONFIGURATION, command, param);
}

void DESFireEV1ISO7816Commands::setConfiguration(const ByteVector &ats)
{
    ByteVector data = ats;
    ByteVector param;
    param.push_back(0x02); // ATS update
 
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    if (crypto->d_auth_method != CM_LEGACY &&
        (crypto->d_auth_method & CryptoMethod::CM_EV1) != CryptoMethod::CM_EV1)
    {
        // The secure messaging of EV2 has its own padding, and a MAC instead of the CRC.
        transmit_full(DFEV1_INS_SET_CONFIGURATION, data, param);
        return;
    }

    if (crypto->d_auth_method == CM_LEGACY)
    {
        short crc = DESFireCrypto::desfire_crc16(&data[0], data.size());
        data.push_back(static_cast<unsigned char>(crc & 0xff));
        data.push_back(static_cast<unsigned char>((crc & 0xff00) >> 8));
    }
    else
    {
        ByteVector calconbuf;
        calconbuf.push_back(DFEV1_INS_SET_CONFIGURATION);
        calconbuf.push_back(0x02);
        calconbuf.insert(calconbuf.end(), ats.begin(), ats.end());
        uint32_t crc = DESFireCrypto::desfire_crc32(&calconbuf[0], calconbuf.size());
        data.push_back(static_cast<unsigned char>(crc & 0xff));
        data.push_back(static_cast<unsigned char>((crc & 0xff00) >> 8));
        data.push_back(static_cast<unsigned char>((crc & 0xff0000) >> 16));
        data.push_back(static_cast<unsigned char>((crc & 0xff000000) >> 24));
    }
    data.push_back(0x80);

    // The CRC is before the padding here: it must not be added again.
    crypto->initBuf();
    ByteVector command = crypto->desfireEncrypt(data, ByteVector(), false);
    command.insert(command.begin(), param.begin(), param.end());
    const auto result = transmit_plain(DFEV1_INS_SET_CONFIGURATION, command);
    if (crypto->d_auth_method != CM_LEGACY && !result.getData().empty() &&
        !crypto->verifyMAC(true, result.getData()))
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "MAC verification failed.");
    }
}

std::vector<ByteVector> DESFireEV1ISO7816Commands::transmit_frames(unsigned char cmd)
{
    const std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    const bool secured =
        crypto->d_auth_method != CM_LEGACY && !crypto->d_sessionKey.empty();

    std::vector<ByteVector> frames;
    ByteVector all;
    auto result = secured ? transmit_nomacv(cmd) : transmit_plain(cmd);
    for (;;)
    {
        frames.push_back(result.getData());
        all.insert(all.end(), result.getData().begin(), result.getData().end());
        if (result.getSW2() != DF_INS_ADDITIONAL_FRAME)
            break;
        result = transmit_plain(DF_INS_ADDITIONAL_FRAME);
    }

    if (secured)
    {
        crypto->initBuf();
        if (!crypto->verifyMAC(true, all))
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "MAC verification failed.");

        // Nothing prevents the card from splitting the MAC.
        size_t macSize = crypto->d_mac_size;
        for (auto frame = frames.rbegin(); frame != frames.rend() && macSize > 0; ++frame)
        {
            const size_t size = (std::min)(macSize, frame->size());
            frame->resize(frame->size() - size);
            macSize -= size;
        }
    }
    return frames;
}

ISO7816Response DESFireEV1ISO7816Commands::transmit(unsigned char cmd,
                                                    const ByteVector &buf,
                                                    unsigned char lc, bool forceLc)
{
    ByteVector CMAC;
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    if (crypto->d_auth_method != CM_LEGACY && cmd != DF_INS_ADDITIONAL_FRAME && crypto->d_sessionKey.size() > 0)
    {
        ByteVector apdu_command;
        apdu_command.push_back(cmd);
        apdu_command.insert(apdu_command.end(), buf.begin(), buf.end());
        crypto->desfire_cmac(apdu_command); // Ignore result
    }

    auto r = transmit_plain(cmd, buf, lc, forceLc);
    if (crypto->d_auth_method != CM_LEGACY && cmd != DF_INS_ADDITIONAL_FRAME &&
        r.getData().size() >= 8 && r.getSW2() != DF_INS_ADDITIONAL_FRAME &&
        crypto->d_sessionKey.size() > 0)
    {
        ByteVector response = ByteVector(r.getData().begin(), r.getData().end() - 8);
        response.push_back(r.getSW2());

        CMAC = crypto->desfire_cmac(response);

        auto rCMAC = ByteVector(r.getData().end() - 8, r.getData().end());
        LOG(LogLevel::DEBUGS) << "Checking computed CMAC " << BufferHelper::getHex(CMAC) << " with received CMAC " << BufferHelper::getHex(rCMAC);
        EXCEPTION_ASSERT_WITH_LOG(rCMAC == CMAC,
                                  LibLogicalAccessException, "Wrong CMAC.");

        r = ISO7816Response(ByteVector(r.getData().begin(), r.getData().end() - 8),
                            r.getSW1(), r.getSW2());
    }

    return r;
}

ISO7816Response DESFireEV1ISO7816Commands::transmit_plain(unsigned char cmd,
                                                          unsigned char lc)
{
    return transmit_plain(cmd, ByteVector(), lc, true);
}

ISO7816Response DESFireEV1ISO7816Commands::transmit_plain(unsigned char cmd,
                                                          const ByteVector &buf,
                                                          unsigned char lc, bool forceLc)
{
    return DESFireISO7816Commands::transmit(cmd, buf, lc, forceLc);
}

ISO7816Response DESFireEV1ISO7816Commands::transmit_full(unsigned char cmd,
                                                         unsigned char lc)
{
    return transmit_full(cmd, ByteVector(), ByteVector(), lc, true);
}

ISO7816Response DESFireEV1ISO7816Commands::transmit_full(unsigned char cmd,
                                                         const ByteVector &buf,
                                                         ByteVector param,
                                                         unsigned char lc, bool forceLc)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    ByteVector fparams = param;
    fparams.insert(fparams.begin(), cmd);
    ByteVector encBuffer = crypto->desfireEncrypt(buf, fparams);
    encBuffer.insert(encBuffer.begin(), param.begin(), param.end());
    ISO7816Response r = DESFireISO7816Commands::transmit(cmd, encBuffer, lc, forceLc);

    // MAC check is done inside desfireDecrypt on EV2 Crypto implementation
    // We directly check MAC and decipher the data
    if ((crypto->d_auth_method & CryptoMethod::CM_EV1) == CryptoMethod::CM_EV1 && r.getData().size() == crypto->d_mac_size)
    {
        crypto->initBuf();
        // That means this helper doesn't support command chaining (0xAF) for now
        if (!crypto->verifyMAC(true, r.getData()))
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "MAC verification failed.");
        }
        return ISO7816Response({}, r.getSW1(), r.getSW2());
    }

    crypto->appendDecipherData(r.getData());
    return ISO7816Response(crypto->desfireDecrypt(0), r.getSW1(), r.getSW2());
}

ISO7816Response DESFireEV1ISO7816Commands::transmit_nomacv(unsigned char cmd,
                                                           unsigned char lc)
{
    return transmit_nomacv(cmd, ByteVector(), lc, true);
}

ISO7816Response DESFireEV1ISO7816Commands::transmit_nomacv(unsigned char cmd,
                                                           const ByteVector &buf,
                                                           unsigned char lc, bool forceLc)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    if (crypto->d_auth_method != CM_LEGACY && cmd != DF_INS_ADDITIONAL_FRAME)
    {
        ByteVector apdu_command;
        apdu_command.push_back(cmd);
        apdu_command.insert(apdu_command.end(), buf.begin(), buf.end());
        crypto->desfire_cmac(apdu_command);
    }

    return DESFireISO7816Commands::transmit(cmd, buf, lc, forceLc);
}

void DESFireEV1ISO7816Commands::selectApplication(unsigned int aid)
{
    DESFireISO7816Commands::selectApplication(aid);
}

void DESFireEV1ISO7816Commands::onAuthenticated()
{
    // If we don't have the real UID, we retrieve it
    if (!getDESFireChip()->hasRealUID())
    {
        getChip()->setChipIdentifier(getCardUID());
        getDESFireChip()->setHasRealUID(true);
        getDESFireChip()->getCrypto()->setIdentifier(getChip()->getChipIdentifier());
    }
}

void DESFireEV1ISO7816Commands::aes_iso_authenticate(
    std::shared_ptr<DESFireKey> currentKey, bool isMasterCardKey, unsigned char keyno)
{

    AESCryptoService aes_crypto;
    unsigned char le;
    std::shared_ptr<DESFireKey> key = std::make_shared<DESFireKey>(*currentKey);
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    auto diversify = getKeyInformations(key, keyno);
    const auto operationKey = prepareAESAuthenticationKey(key, diversify);
    ByteVector iv = {};
    le = 16;

    auto iso7816cmd   = getISO7816Commands();
    ByteVector RPICC1 = iso7816cmd->getChallenge(le);
    EXCEPTION_ASSERT_WITH_LOG(RPICC1.size() == le, LibLogicalAccessException,
                              "Invalid ISO authentication challenge length.");

    ByteVector RPCD1;
    RPCD1.resize(le);

    EXCEPTION_ASSERT_WITH_LOG(RAND_status() == 1, LibLogicalAccessException,
                              "Insufficient enthropy source");
    if (RAND_bytes(&RPCD1[0], static_cast<int>(RPCD1.size())) != 1)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Cannot retrieve cryptographically strong bytes");
    }
    ByteVector makecrypt1;
    makecrypt1.insert(makecrypt1.end(), RPCD1.begin(), RPCD1.end());
    makecrypt1.insert(makecrypt1.end(), RPICC1.begin(), RPICC1.end());
    ByteVector cryptogram = aes_crypto.aes_encrypt(makecrypt1, {}, operationKey);
    EXCEPTION_ASSERT_WITH_LOG(cryptogram.size() == 2 * le, LibLogicalAccessException,
                              "Invalid AES ISO authentication cryptogram length.");
    iv                    = ByteVector(cryptogram.end() - 16, cryptogram.end());
    iso7816cmd->externalAuthenticate(DF_ALG_AES, isMasterCardKey, keyno, cryptogram);

    ByteVector RPCD2;
    RPCD2.resize(le);

    EXCEPTION_ASSERT_WITH_LOG(RAND_status() == 1, LibLogicalAccessException,
                              "Insufficient enthropy source");
    if (RAND_bytes(&RPCD2[0], static_cast<int>(RPCD2.size())) != 1)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Cannot retrieve cryptographically strong bytes");
    }
    cryptogram = iso7816cmd->internalAuthenticate(DF_ALG_AES, isMasterCardKey, keyno,
                                                  RPCD2, 2 * le);

    if (cryptogram.size() < 1)
        THROW_EXCEPTION_WITH_LOG(CardException, "iso_authenticate wrong internal data.");

    ByteVector response = aes_crypto.aes_decrypt(cryptogram, iv, operationKey);
    EXCEPTION_ASSERT_WITH_LOG(response.size() == 2 * le, LibLogicalAccessException,
                              "Invalid AES ISO authentication response length.");

    ByteVector RPICC2 = ByteVector(response.begin(), response.begin() + le);
    ByteVector RPCD2a = ByteVector(response.begin() + le, response.end());

    EXCEPTION_ASSERT_WITH_LOG(RPCD2 == RPCD2a, CardException,
                              "Integrity error : host part of mutual authentication");

    crypto->d_currentKeyNo = keyno;

    crypto->d_sessionKey.clear();
    crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin(),
                                RPCD1.begin() + 4);
    crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin(),
                                RPICC2.begin() + 4);
    crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPCD1.begin() + 12,
                                RPCD1.begin() + 16);
    crypto->d_sessionKey.insert(crypto->d_sessionKey.end(), RPICC2.begin() + 12,
                                RPICC2.begin() + 16);

    authenticate_crypto_finalize(key, CryptoMethod::CM_EV1_ISO);
    onAuthenticated();
}
}

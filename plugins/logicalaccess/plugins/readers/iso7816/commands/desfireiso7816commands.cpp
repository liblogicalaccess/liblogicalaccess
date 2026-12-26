/**
 * \file desfireiso7816commands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief DESFire ISO7816 commands.
 */

#include <sstream>
#include <algorithm>
#include <cstddef>
#include <iterator>

#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816commands.hpp>
#include "desfiresamauthentication.h"
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav1iso7816commands.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpkeydiversification.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav1keydiversification.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/plugins/cards/samav/samav2commands.hpp>
#include <logicalaccess/plugins/cards/samav/samav2keystorage.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/cards/computermemorykeystorage.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>

namespace logicalaccess
{
namespace
{
/// Gives the SAM of setSAMChip() instead of the one without a name, and the other contexts.
class OwnSAMContextProvider : public KeyStorageContextProvider
{
  public:
    OwnSAMContextProvider(std::shared_ptr<SAMKeyStorageContext> sam,
                          std::shared_ptr<KeyStorageContextProvider> others)
        : sam_(std::move(sam))
        , others_(std::move(others))
    {
    }

    std::shared_ptr<KeyStorageContext>
    getKeyStorageContext(KeyStorageType type, const std::string &name) const override
    {
        if (type == KST_SAM && name == sam_->getName())
            return sam_;
        return others_ ? others_->getKeyStorageContext(type, name) : nullptr;
    }

  private:
    std::shared_ptr<SAMKeyStorageContext> sam_;
    std::shared_ptr<KeyStorageContextProvider> others_;
};
}


namespace
{

// \brief Number of additional access-right sets supported by the protocol.
constexpr std::size_t MAX_ADDITIONAL_ACCESS_RIGHTS_COUNT = 7;

/**
 * \brief Ensure that a byte range is available in a response buffer.
 *
 * Uses subtraction rather than addition to avoid overflow when validating untrusted response data.
 */
void requireBytes(const ByteVector &data, const std::size_t offset, const std::size_t count)
{
    EXCEPTION_ASSERT_WITH_LOG(offset <= data.size() && count <= data.size() - offset,
        LibLogicalAccessException, "Invalid GetFileSettings response : unexpected end of data.");
}

/**
 * \brief Read an unsigned 8-bit little-endian value.
 */
std::uint8_t readUInt8LE(const ByteVector &data, std::size_t &offset)
{
    requireBytes(data, offset, 1);
    return data[offset++];
}

/**
 * \brief Read an unsigned 16-bit little-endian value.
 */
std::uint16_t readUInt16LE(const ByteVector &data, std::size_t &offset)
{
    requireBytes(data, offset, 2);

    const std::uint16_t value =
        static_cast<std::uint16_t>(data[offset]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[offset + 1]) << 8U);

    offset += 2;
    return value;
}

/**
 * \brief Read an unsigned 24-bit little-endian value.
 *
 * The value is returned as a 32-bit integer because C++ has no native 24-bit type.
 */
std::uint32_t readUInt24LE(const ByteVector &data, std::size_t &offset)
{
    requireBytes(data, offset, 3);

    const std::uint32_t value = static_cast<std::uint32_t>(data[offset]) |
                                (static_cast<std::uint32_t>(data[offset + 1]) << 8U) |
                                (static_cast<std::uint32_t>(data[offset + 2]) << 16U);

    offset += 3;
    return value;
}

/**
 * \brief Read an unsigned 32-bit little endian value.
 */
std::uint32_t readUInt32LE(const ByteVector &data, std::size_t &offset)
{
    requireBytes(data, offset, 4);

    const std::uint32_t value = static_cast<std::uint32_t>(data[offset]) |
                                (static_cast<std::uint32_t>(data[offset + 1]) << 8U) |
                                (static_cast<std::uint32_t>(data[offset + 2]) << 16U) |
                                (static_cast<std::uint32_t>(data[offset + 3]) << 24U);

    offset += 4;
    return value;
}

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

/**
 * \brief Decode the four four-bit access conditions contained in a DESFire access-rights word.
 */
DESFireAccessRights decodeAccessRights(const std::uint16_t value)
{
    DESFireAccessRights rights;
    rights.readAccess = static_cast<TaskAccessRights>((value >> 12U) & 0x0FU);
    rights.writeAccess = static_cast<TaskAccessRights>((value >> 8U) & 0x0FU);
    rights.readAndWriteAccess = static_cast<TaskAccessRights>((value >> 4U) & 0x0FU);
    rights.changeAccess = static_cast<TaskAccessRights>(value & 0x0FU);
    return rights;
}

/**
 * \brief Read one DESFire access-rights word from the response.
 */
DESFireAccessRights readAccessRights(const ByteVector &data, std::size_t &offset)
{
    return decodeAccessRights(readUInt16LE(data, offset));
}

/**
 * \brief Read the optional additional access-right sets.
 *
 * The first access-right set is stored in FileSetting::accessRights.
 * This function handles only the additional sets encoded after the file-type-specific parameters.
 */
void readAdditionalAccessRights(const ByteVector &data, std::size_t &offset, unsigned char &count,
                                DESFireAccessRights (&rights)[MAX_ADDITIONAL_ACCESS_RIGHTS_COUNT])
{
    count = 0;

    for (std::size_t i = 0; i < MAX_ADDITIONAL_ACCESS_RIGHTS_COUNT; ++i)
        rights[i] = DESFireAccessRights();

    requireBytes(data, offset, 1);

    count = data[offset++];

    EXCEPTION_ASSERT_WITH_LOG(count <= MAX_ADDITIONAL_ACCESS_RIGHTS_COUNT,
        LibLogicalAccessException, "Invalid GetFileSettings response : NrAddARs exceeds the supported maximum of 7.");

    for (unsigned char i = 0; i < count; ++i)
        rights[i] = readAccessRights(data, offset);
}

/**
 * \brief Parse Secure Dynamic Messaging settings.
 *
 * The presence of each optional field is determined from SDMOptions and SDMAccessRights.
 */
void parseSDM(const ByteVector &data, std::size_t &offset, DESFireCommands::SDMSettings &settings)
{
    requireBytes(data, offset, 1);
    settings.options = data[offset++];

    const std::uint16_t sdmAccessRights = readUInt16LE(data, offset);

    settings.accessRights[0] = static_cast<unsigned char>(sdmAccessRights & 0xFFU);
    settings.accessRights[1] = static_cast<unsigned char>((sdmAccessRights >> 8U) & 0xFFU);

    const unsigned char sdmMetaRead = static_cast<unsigned char>((sdmAccessRights >> 12U) & 0x0FU);
    const unsigned char sdmFileRead = static_cast<unsigned char>((sdmAccessRights >> 8U) & 0x0FU);
    // NTAG X DNA signs with an ECC key instead of a MAC, always 0xF for the other cards.
    const unsigned char sdmFileRead2 = static_cast<unsigned char>((sdmAccessRights >> 4U) & 0x0FU);
    const bool authenticated         = sdmFileRead != 0x0FU || sdmFileRead2 != 0x0FU;

    if ((settings.options & 0x80U) != 0U && sdmMetaRead == 0x0EU)
    {
        writeUInt24LE(settings.vcuidOffset, readUInt24LE(data, offset));
        settings.hasVcuidOffset = true;
    }

    if ((settings.options & 0x40U) != 0U && sdmMetaRead == 0x0EU)
    {
        writeUInt24LE(settings.sdmReadCounterOffset, readUInt24LE(data, offset));
        settings.hasSdmReadCounterOffset = true;
    }

    if (sdmMetaRead != 0x0EU && sdmMetaRead != 0x0FU)
    {
        writeUInt24LE(settings.piccDataOffset, readUInt24LE(data, offset));
        settings.hasPiccDataOffset = true;
    }

    if ((settings.options & 0x08U) != 0U)
    {
        writeUInt24LE(settings.gpioStatusOffset, readUInt24LE(data, offset));
        settings.hasGpioStatusOffset = true;
    }

    if (authenticated)
    {
        writeUInt24LE(settings.sdmMacInputOffset, readUInt24LE(data, offset));
        settings.hasSdmMacInputOffset = true;
    }

    if ((settings.options & 0x10U) != 0U && sdmFileRead != 0x0FU)
    {
        writeUInt24LE(settings.sdmEncOffset, readUInt24LE(data, offset));
        writeUInt24LE(settings.sdmEncLength, readUInt24LE(data, offset));
        settings.hasSdmEncOffset = true;
        settings.hasSdmEncLength = true;
    }

    if (authenticated)
    {
        writeUInt24LE(settings.sdmMacOffset, readUInt24LE(data, offset));
        settings.hasSdmMacOffset = true;
    }

    if ((settings.options & 0x20U) != 0U)
    {
        writeUInt24LE(settings.sdmReadCounterLimit, readUInt24LE(data, offset));
        settings.hasSdmReadCounterLimit = true;
    }
}

/**
 * \brief Parse Standard Data, Backup Data, or DUOX CRL file settings.
 *
 * The common data-file portion is shared by all supported implementations.
 * DUOX-specific CRL information is handled by the caller so the generic data file parser doesn't accidentally
 * interpret bytes belonging to another card.
 */
void parseDataFile(const ByteVector &data, std::size_t &offset, DESFireCommands::DataFileSetting &settings,
                   const unsigned char fileOption, const bool sdmSupported)
{
    writeUInt24LE(settings.fileSize, readUInt24LE(data, offset));

    if ((fileOption & 0x80U) != 0U)
        readAdditionalAccessRights(data, offset, settings.nrAddARs, settings.additionalAccessRights);

    if (sdmSupported && (fileOption & 0x40U) != 0U)
    {
        settings.hasSDM = true;
        parseSDM(data, offset, settings.sdm);
    }
}

/**
 * \brief Parse Value file settings.
 */
void parseValueFile(const ByteVector &data, std::size_t &offset, DESFireCommands::ValueFileSetting &settings,
                    const unsigned char fileOption)
{
    settings.lowerLimit = static_cast<std::int32_t>(readUInt32LE(data, offset));
    settings.upperLimit = static_cast<std::int32_t>(readUInt32LE(data, offset));
    settings.limitedCreditValue = static_cast<std::int32_t>(readUInt32LE(data, offset));

    requireBytes(data, offset, 1);

    const unsigned char limitedCreditOptions = data[offset++];

    EXCEPTION_ASSERT_WITH_LOG((limitedCreditOptions & 0xFCU) == 0U,
        LibLogicalAccessException, "Invalid GetFileSettings response : reserved Value File option bits are set.");

    settings.limitedCreditEnabled = (limitedCreditOptions & 0x01U) != 0U;
    settings.freeGetValue = (limitedCreditOptions & 0x02U) != 0U;

    if ((fileOption & 0x80U) != 0U)
        readAdditionalAccessRights(data, offset, settings.nrAddARs, settings.additionalAccessRights);
}

/**
 * \brief Parse Linear Record or Cyclic Record file settings.
 */
void parseRecordFile(const ByteVector &data, std::size_t &offset, DESFireCommands::RecordFileSetting &settings,
                     const unsigned char fileOption)
{
    const std::uint16_t recordSize = readUInt24LE(data, offset);
    const std::uint32_t maxNumberRecords = readUInt24LE(data, offset);
    const std::uint32_t currentNumberRecords = readUInt24LE(data, offset);

    EXCEPTION_ASSERT_WITH_LOG(currentNumberRecords <= maxNumberRecords,
        LibLogicalAccessException, "Invalid GetFileSettings response : current record count exceeds maximum record count.");

    writeUInt24LE(settings.recordSize, recordSize);
    writeUInt24LE(settings.maxNumberRecords, maxNumberRecords);
    writeUInt24LE(settings.currentNumberRecords, currentNumberRecords);

    if ((fileOption & 0x80U) != 0U)
        readAdditionalAccessRights(data, offset, settings.nrAddARs, settings.additionalAccessRights);
}

/**
 * \brief Parse Transaction MAC file settings.
 *
 * Transaction MAC file configuration is not supported by DESFire EV1.
 * This parser only decodes the response representation used by cards supporting the Transaction MAC file type.
 */
void parseTransactionMacFile(const ByteVector &data, std::size_t &offset,
                                    DESFireCommands::TransactionMacFileSetting &settings,
                                    const unsigned char fileOption)
{
    settings.tmKeyOption = static_cast<unsigned char>(readUInt8LE(data, offset));

    const unsigned char keyType = static_cast<unsigned char>(settings.tmKeyOption & 0x03U);
    settings.transactionSignature = (settings.tmKeyOption & 0x80U) != 0U;

    if (keyType != 0x00U)
    {
        requireBytes(data, offset, 1);
        settings.tmKeyVersion    = data[offset++];
        settings.hasTmKeyVersion = true;
    }

    if (settings.transactionSignature)
    {
        requireBytes(data, offset, 1);
        settings.transactionSignatureKeyNo = data[offset++];

        EXCEPTION_ASSERT_WITH_LOG((settings.transactionSignatureKeyNo & 0xF8U) == 0U, LibLogicalAccessException,
            "Invalid GetFileSettings response : reserved Transaction Signature KeyNo bits are set.");

        settings.hasTransactionSignatureKeyNo = true;
    }

    // These fields are DUOX-specific.
    if ((fileOption & 0x40U) != 0U)
    {
        settings.tmiExclusionFileMap = readUInt32LE(data, offset);
        settings.hasTmiExclusionFileMap = true;
    }

    if ((fileOption & 0x20U) != 0U)
    {
        settings.tmcLimit = readUInt32LE(data, offset);
        settings.hasTmcLimit = true;
    }
}

} // namespace

DESFireISO7816Commands::DESFireISO7816Commands()
    : DESFireCommands(CMD_DESFIREISO7816)
{
}

DESFireISO7816Commands::DESFireISO7816Commands(std::string ct)
    : DESFireCommands(ct)
{
}

DESFireISO7816Commands::~DESFireISO7816Commands()
{
}

void DESFireISO7816Commands::erase()
{
    auto result = transmit(DF_INS_FORMAT_PICC);
    if (result.getSW1() != 0x91 || result.getSW2() != 0x00)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Erase command failed.");
}

DESFireCommands::DESFireCardVersion DESFireISO7816Commands::getVersion()
{
    constexpr std::size_t VERSION_FRAME_SIZE       = 7;
    constexpr std::size_t MANUFACTURING_FRAME_SIZE = 14;
    // The identifier has its format and its length before it, if it isn't a 7-byte one.
    constexpr std::size_t LONG_UID_SIZE                 = 10;
    constexpr std::size_t LONG_MANUFACTURING_FRAME_SIZE = 19;

    DESFireCardVersion dataVersion{};

    const auto parseVersionFrame = [VERSION_FRAME_SIZE](DESFireVersionInfo &version, const ByteVector &data) -> bool
    {
        if (data.size() != VERSION_FRAME_SIZE)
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

    auto result = transmit(DF_INS_GET_VERSION);

    if (!parseVersionFrame(dataVersion.hardware, result.getData()) || result.getSW2() != DF_INS_ADDITIONAL_FRAME)
        return dataVersion;

    result = transmit(DF_INS_ADDITIONAL_FRAME);

    if (!parseVersionFrame(dataVersion.software, result.getData()) || result.getSW2() != DF_INS_ADDITIONAL_FRAME)
        return dataVersion;

    result = transmit(DF_INS_ADDITIONAL_FRAME);

    if (result.getSW2() != 0x00)
        return dataVersion;

    ByteVector data = result.getData();
    if (data.size() == LONG_MANUFACTURING_FRAME_SIZE && data[1] == LONG_UID_SIZE)
    {
        dataVersion.manufacturing.uid.assign(data.begin() + 2, data.begin() + 2 + LONG_UID_SIZE);
        dataVersion.manufacturing.batchNo.assign(data.begin() + 12, data.begin() + 17);
        dataVersion.manufacturing.cwProd   = data[17];
        dataVersion.manufacturing.yearProd = data[18];
        return dataVersion;
    }
    if (data.size() != MANUFACTURING_FRAME_SIZE)
        return dataVersion;

    dataVersion.manufacturing.uid.assign(data.begin(), data.begin() + 7);
    dataVersion.manufacturing.batchNo.assign(data.begin() + 7, data.begin() + 12);
    dataVersion.manufacturing.cwProd   = data[12];
    dataVersion.manufacturing.yearProd = data[13];

    return dataVersion;
}

void DESFireISO7816Commands::selectApplication(unsigned int aid)
{
    ByteVector command; //, samaid;
    DESFireLocation::convertUIntToAid(aid, command);

    DESFireISO7816Commands::transmit(DF_INS_SELECT_APPLICATION, command);

     // We directly select the keyentry to use so no need to select the app
    if (getSAMChip())
    {
        LOG(LogLevel::INFOS) << "SelectApplication on SAM chip...";
        ByteVector samaid;
        DESFireLocation::convertUIntToAid(aid, samaid);
        std::reverse(samaid.begin(), samaid.end());
        try
        {
            if (getSAMChip()->getCardType() == "SAM_AV1")
                std::dynamic_pointer_cast<SAMCommands<KeyEntryAV1Information, SETAV1> >(getSAMChip()->getCommands())->selectApplication(samaid);
            else if (getSAMChip()->getCardType() == "SAM_AV2" || getSAMChip()->getCardType() == "SAM_AV3")
                std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2> >(getSAMChip()->getCommands())->selectApplication(samaid);
        }
        catch(const std::exception&) { }
    }

    getDESFireChip()->getCrypto()->selectApplication(aid);
}

void DESFireISO7816Commands::createApplication(unsigned int aid,
                                               DESFireKeySettings settings,
                                               unsigned char maxNbKeys)
{
    ByteVector command;

    DESFireLocation::convertUIntToAid(aid, command);
    command.push_back(static_cast<unsigned char>(settings));
    command.push_back(static_cast<unsigned char>(maxNbKeys));

    transmit(DF_INS_CREATE_APPLICATION, command, sizeof(command));
}

void DESFireISO7816Commands::deleteApplication(unsigned int aid)
{
    ByteVector command;

    DESFireLocation::convertUIntToAid(aid, command);

    transmit(DF_INS_DELETE_APPLICATION, command, sizeof(command));
}

std::vector<unsigned int> DESFireISO7816Commands::getApplicationIDs()
{
    std::vector<unsigned int> aids;
    auto result = transmit(DF_INS_GET_APPLICATION_IDS);

    while (result.getSW2() == DF_INS_ADDITIONAL_FRAME)
    {
        for (size_t i = 0; i + 3 <= result.getData().size(); i += 3)
        {
            ByteVector aid(result.getData().begin() + i, result.getData().begin() + i + 3);
            aids.push_back(DESFireLocation::convertAidToUInt(aid));
        }

        result = transmit(DF_INS_ADDITIONAL_FRAME);
    }

    for (size_t i = 0; i + 3 <= result.getData().size(); i += 3)
    {
        ByteVector aid(result.getData().begin() + i, result.getData().begin() + i + 3);
        aids.push_back(DESFireLocation::convertAidToUInt(aid));
    }

    return aids;
}

ByteVector
DESFireISO7816Commands::getChangeKeySAMCryptogram(unsigned char keyno,
                                                  std::shared_ptr<DESFireKey> key,
                                                  bool changeKeyEV2,
                                                  unsigned char keysetno) const
{
    std::shared_ptr<SAMKeyStorage> samsks =
        std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage());

    const auto samChip = samsks ? getSAMChip(samsks->getContextName()) : nullptr;
    if (!samChip)
        THROW_EXCEPTION_WITH_LOG(
            LibLogicalAccessException,
            "SAMKeyStorage set on the key but no SAM reader has been set.");

    std::shared_ptr<SAMCommands<KeyEntryAV1Information, SETAV1>> samav1commands =
        std::dynamic_pointer_cast<SAMCommands<KeyEntryAV1Information, SETAV1>>(
            samChip->getCommands());
    std::shared_ptr<SAMCommands<KeyEntryAV2Information, SETAV2>> samav2commands =
        std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
            samChip->getCommands());

    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    std::shared_ptr<DESFireKey> oldkey =
        std::dynamic_pointer_cast<DESFireKey>(crypto->getKey(0, keyno));

    // The SAM needs the current key, and the session opened with the authentication key.
    for (const auto &usedKey : {oldkey, crypto->getKey(0, crypto->d_currentKeyNo)})
    {
        const auto usedStorage =
            std::dynamic_pointer_cast<SAMKeyStorage>(usedKey ? usedKey->getKeyStorage() : nullptr);
        EXCEPTION_ASSERT_WITH_LOG(!usedStorage ||
                                      usedStorage->getContextName() == samsks->getContextName(),
                                  LibLogicalAccessException,
                                  "The keys used to change a key must be in the same SAM.");
    }

    ChangeKeyInfo samck;
    memset(&samck, 0x00, sizeof(samck));
    samck.currentKeySlotNo = 0;
    samck.isMasterKey      = (crypto->d_currentAid == 0 && keyno == 0x00);
    samck.newKeySlotNo     = samsks->getKeySlot();
    samck.newKeySlotV      = key->getKeyVersion();
    samck.desfireNumber    = keyno;
    samck.useChangeKeyEV2  = changeKeyEV2;
    samck.keysetNumber     = keysetno;

    
    if (crypto->d_currentKeyNo != keyno)
    {
        const std::shared_ptr<SAMKeyStorage> oldsamks =
            std::dynamic_pointer_cast<SAMKeyStorage>(oldkey->getKeyStorage());
        if (!oldsamks)
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                "Current key required on SAM to change the key.");
        }
        
        samck.currentKeySlotNo = oldsamks->getKeySlot();
        samck.currentKeySlotV  = oldkey->getKeyVersion();
        samck.oldKeyInvolvement = (keyno == 0xE);
    }
    else
    {
        samck.oldKeyInvolvement = true;
    }

    ChangeKeyDiversification keyDiv;
    memset(&keyDiv, 0x00, sizeof(keyDiv));
    // keyDiv.divInput points to one of these
    ByteVector diversifyNew, diversifyOld;
    if (std::dynamic_pointer_cast<NXPKeyDiversification>(key->getKeyDiversification()) ||
        std::dynamic_pointer_cast<NXPKeyDiversification>(oldkey->getKeyDiversification()))
    {
        std::shared_ptr<KeyDiversification> nxpdiv    = key->getKeyDiversification();
        std::shared_ptr<KeyDiversification> oldnxpdiv = oldkey->getKeyDiversification();

        if (nxpdiv)
        {
            nxpdiv->initDiversification(crypto->getIdentifier(), crypto->d_currentAid,
                                        key, keyno, diversifyNew);
            keyDiv.diversifyNew = 0x01;
            keyDiv.divInput     = diversifyNew.data();
            keyDiv.divInputSize = static_cast<unsigned char>(diversifyNew.size());
        }

        if (oldnxpdiv)
        {
            oldnxpdiv->initDiversification(crypto->getIdentifier(), crypto->d_currentAid,
                                           oldkey, keyno, diversifyOld);
            if (!keyDiv.divInput)
            {
                keyDiv.divInput = diversifyOld.data();
                keyDiv.divInputSize = static_cast<unsigned char>(diversifyOld.size());
            }

            if (nxpdiv && diversifyNew.size() != 0 &&
                diversifyNew != diversifyOld &&
                typeid(*nxpdiv) != typeid(*oldnxpdiv))
                THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                         "Current and New Key should have the same "
                                         "system identifier and same NXP Div type.");

            keyDiv.diversifyCurrent = 0x01;
        }

        if (std::dynamic_pointer_cast<NXPAV2KeyDiversification>(nxpdiv) ||
            std::dynamic_pointer_cast<NXPAV2KeyDiversification>(oldnxpdiv))
            keyDiv.divType = SAMAV2;
        else
            keyDiv.divType = SAMAV1;
    }

    if (crypto->d_auth_method != CM_LEGACY)
    {
        // AES has keep IV option, need to load current IV
        if (samav1commands)
            samav1commands->loadInitVector(crypto->d_lastIV);
        else
            samav2commands->loadInitVector(crypto->d_lastIV);
    }

    ByteVector ret;
    if (samav1commands)
        ret = samav1commands->changeKeyPICC(samck, keyDiv);
    else
        ret = samav2commands->changeKeyPICC(samck, keyDiv);

    if (crypto->d_cipher)
    {
        EXCEPTION_ASSERT_WITH_LOG(ret.size() >= crypto->d_cipher->getBlockSize(),
                                  LibLogicalAccessException,
                                  "The SAM returned a too short cryptogram.");
        crypto->d_lastIV.clear();
        crypto->d_lastIV.resize(crypto->d_cipher->getBlockSize());
        copy(ret.end() - crypto->d_cipher->getBlockSize(), ret.end(), crypto->d_lastIV.begin());
    }
    return ret;
}

uint8_t DESFireISO7816Commands::getKeyVersion(uint8_t keyno)
{
    ByteVector command;
    command.push_back(keyno);
    auto result = transmit(DF_INS_GET_KEY_VERSION, command).getData();
    if (result.size() < 1)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Invalid response for getKeyVersion.");
    return result[0];
}

ByteVector DESFireISO7816Commands::getKeyDiversificationInput(
    std::shared_ptr<DESFireKey> key, uint8_t keyno) const
{
    ByteVector diversify;
    if (key && key->getKeyDiversification())
    {
        auto crypto = getDESFireChip()->getCrypto();
        key->getKeyDiversification()->initDiversification(
            crypto->getIdentifier(), crypto->d_currentAid, key, keyno, diversify);
    }
    return diversify;
}

ByteVector DESFireISO7816Commands::getKeyInformations(std::shared_ptr<DESFireKey> key,
                                                      uint8_t keyno) const
{
    ByteVector diversify = getKeyDiversificationInput(key, keyno);
    if (key)
    {
        auto samKeyStorage = std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage());
        if (samKeyStorage && samKeyStorage->getDumpKey())
            getKeyFromSAM(key, diversify);
    }

    return diversify;
}

ByteVector DESFireISO7816Commands::prepareChangeKey(std::shared_ptr<DESFireKey> key,
                                                    uint8_t keyno) const
{
    if (key)
        key->setKeyStorage(resolveKeyStorage(key, getKeyStorageContextProvider()));
    return getKeyInformations(key, keyno);
}

std::shared_ptr<KeyStorageContextProvider>
DESFireISO7816Commands::getKeyStorageContextProvider() const
{
    const auto chip     = getChip();
    const auto provider = chip ? chip->getKeyStorageContextProvider() : nullptr;
    if (!d_ownSAMContext)
        return provider;
    return std::make_shared<OwnSAMContextProvider>(d_ownSAMContext, provider);
}

void DESFireISO7816Commands::setSAMChip(std::shared_ptr<SAMChip> t)
{
    d_ownSAMContext = std::make_shared<SAMKeyStorageContext>();
    d_ownSAMContext->setSAMChip(t);
}

std::shared_ptr<SAMChip> DESFireISO7816Commands::getSAMChip(const std::string &contextName) const
{
    const auto provider = getKeyStorageContextProvider();
    const auto context  = std::dynamic_pointer_cast<SAMKeyStorageContext>(
        provider ? provider->getKeyStorageContext(KST_SAM, contextName) : nullptr);
    return context ? context->getSAMChip() : nullptr;
}

std::shared_ptr<DESFireKey> DESFireISO7816Commands::prepareAESAuthenticationKey(
    std::shared_ptr<DESFireKey> key, const ByteVector &diversification) const
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage(), LibLogicalAccessException,
                              "AES authentication requires a key storage.");
    const auto keyType = key->getKeyType();
    const auto keyLength = key->getLength();
    EXCEPTION_ASSERT_WITH_LOG((keyType == DF_KEY_AES && keyLength == DESFIRE_AES_KEY_SIZE) ||
                              (keyType == DF_KEY_AES256 && keyLength == DESFIRE_AES256_KEY_SIZE),
                              LibLogicalAccessException, "Invalid AES authentication key type or length.");
    key = bindKeyStorage(key, getKeyStorageContextProvider());
    if (key->getKeyDiversification() && !diversification.empty())
    {
        auto operationKey = std::make_shared<DESFireKey>(*key);
        key->getKeyStorage()->diversifyKey(operationKey, diversification);
        EXCEPTION_ASSERT_WITH_LOG(operationKey->getKeyType() == keyType &&
                                  operationKey->getLength() == keyLength,
                                  LibLogicalAccessException, "Invalid diversified AES authentication key.");
        key = operationKey;
    }
    EXCEPTION_ASSERT_WITH_LOG(key->getKeyStorage() && key->getKeyStorage()->supportsAES(),
                              LibLogicalAccessException, "Key storage does not support AES operations.");
    return key;
}

bool DESFireISO7816Commands::authenticateWithKeyStorage(
    DESFireAuthenticationMode mode, uint8_t keyno, std::shared_ptr<DESFireKey> currentKey,
    const DESFireKeyAuthentication::Exchange &exchange,
    std::shared_ptr<ISO7816Commands> isoCommands,
    DESFireAuthenticationOptions options)
{
    EXCEPTION_ASSERT_WITH_LOG(currentKey && currentKey->getKeyStorage(),
                              LibLogicalAccessException, "Authentication requires a key storage.");
    auto storage = currentKey->getKeyStorage();
    auto samStorage = std::dynamic_pointer_cast<SAMKeyStorage>(storage);
    if (samStorage && samStorage->getUseOfflineCrypto())
    {
        EXCEPTION_ASSERT_WITH_LOG(!samStorage->getDumpKey(), LibLogicalAccessException,
                                  "SAM Offline Crypto cannot be combined with DumpKey.");
        EXCEPTION_ASSERT_WITH_LOG(currentKey->getKeyType() == DF_KEY_AES ||
                                  currentKey->getKeyType() == DF_KEY_AES256,
                                  LibLogicalAccessException,
                                  "SAM Offline Crypto authentication currently requires an AES key.");
        EXCEPTION_ASSERT_WITH_LOG(mode == DESFireAuthenticationMode::EV1NativeAES ||
                                  mode == DESFireAuthenticationMode::ISO7816 ||
                                  mode == DESFireAuthenticationMode::EV2First ||
                                  mode == DESFireAuthenticationMode::DUOXFirst ||
                                  mode == DESFireAuthenticationMode::DUOXNonFirst,
                                  LibLogicalAccessException,
                                  "This authentication mode cannot use SAM Offline Crypto.");
        EXCEPTION_ASSERT_WITH_LOG((mode != DESFireAuthenticationMode::ISO7816 &&
                                   mode != DESFireAuthenticationMode::EV1NativeAES) ||
                                  currentKey->getKeyType() == DF_KEY_AES,
                                  LibLogicalAccessException,
                                  "EV1 authentication requires an AES-128 key.");
        return false;
    }
    auto capability = std::dynamic_pointer_cast<DESFireKeyAuthentication>(storage);
    if (!capability || !capability->supportsAuthentication(mode))
    {
        capability = samStorage ? std::make_shared<DESFireSAMAuthentication>(*this, samStorage)
                                : nullptr;
    }
    if (!capability || !capability->supportsAuthentication(mode))
        return false;

    auto crypto = getDESFireChip()->getCrypto();
    auto key = std::make_shared<DESFireKey>(*currentKey);
    auto ev2Crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(crypto);
    const bool duoxFirst = mode == DESFireAuthenticationMode::DUOXFirst;
    const bool duoxNonFirst = mode == DESFireAuthenticationMode::DUOXNonFirst;
    const bool ev2Mode = mode == DESFireAuthenticationMode::EV2First || duoxFirst || duoxNonFirst;
    EXCEPTION_ASSERT_WITH_LOG(!ev2Mode || ev2Crypto,
                              LibLogicalAccessException, "EV2 authentication requires EV2 crypto.");

    if (duoxNonFirst)
    {
        EXCEPTION_ASSERT_WITH_LOG(usesEV2Crypto(crypto->d_auth_method), LibLogicalAccessException,
                                  "NonFirst authentication requires an active EV2 session.");
        options.transactionIdentifier = ev2Crypto->getTI();
        options.commandCounter = ev2Crypto->getCmdCtr();
    }
    else
        crypto->invalidateAuthentication();
    try
    {
        DESFireAuthenticationResult result;
        security::SecureZeroGuard resultGuard{&result.sessionKey, &result.macSessionKey};
        auto diversification = getKeyDiversificationInput(key, keyno);
        result = capability->authenticate(mode, keyno, key,
                                          diversification, exchange, isoCommands, options);

        const auto sessionLength = duoxFirst || duoxNonFirst ? currentKey->getLength()
                                   : currentKey->getKeyType() == DF_KEY_3K3DES ? 24U : 16U;
        EXCEPTION_ASSERT_WITH_LOG(result.sessionKey.size() == sessionLength,
                                  LibLogicalAccessException, "Invalid authentication session key length.");
        if (ev2Mode)
        {
            EXCEPTION_ASSERT_WITH_LOG(result.macSessionKey.size() == sessionLength &&
                                      (duoxNonFirst || result.transactionIdentifier.size() == 4) &&
                                      (!duoxNonFirst || (result.transactionIdentifier.empty() &&
                                                        result.commandCounter == 0)) &&
                                      (!duoxFirst || result.commandCounter == 0),
                                      LibLogicalAccessException, "Invalid EV2 authentication session material.");
            ev2Crypto->d_macSessionKey = result.macSessionKey;
            if (!duoxNonFirst)
            {
                ev2Crypto->initializeSecureMessagingState();
                ev2Crypto->setTI(result.transactionIdentifier);
                ev2Crypto->setCmdCtr(result.commandCounter);
            }
        }
        else if (mode != DESFireAuthenticationMode::Legacy)
        {
            authenticate_crypto_finalize(currentKey, mode == DESFireAuthenticationMode::ISO7816
                                                        ? CM_EV1_ISO : CM_EV1);
        }
        crypto->d_sessionKey = result.sessionKey;
        if (!duoxNonFirst)
            crypto->d_auth_method = mode == DESFireAuthenticationMode::EV2First ? CM_EV2
                                    : duoxFirst ? CM_DUOX
                                    : mode == DESFireAuthenticationMode::Legacy ? CM_LEGACY
                                    : mode == DESFireAuthenticationMode::ISO7816 ? CM_EV1_ISO : CM_EV1;
        crypto->d_currentKeyNo = keyno;
        crypto->setKey(crypto->d_currentAid, 0, keyno, currentKey);
    }
    catch (...)
    {
        crypto->invalidateAuthentication();
        throw;
    }
    return true;
}

bool DESFireISO7816Commands::checkChangeKeySAMKeyStorage(
    unsigned char keyno, std::shared_ptr<DESFireKey> oldkey,
    std::shared_ptr<DESFireKey> key)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    std::shared_ptr<SAMKeyStorage> oldSamKeyStorage;
    if (oldkey)
        oldSamKeyStorage = std::dynamic_pointer_cast<SAMKeyStorage>(oldkey->getKeyStorage());
    auto newSamKeyStorage = std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage());
    if ((oldSamKeyStorage && !oldSamKeyStorage->getDumpKey()) && !newSamKeyStorage)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Both keys need to be set in the SAM.");

    return (newSamKeyStorage && !newSamKeyStorage->getDumpKey());
}

void DESFireISO7816Commands::changeKey(unsigned char keyno,
                                       std::shared_ptr<DESFireKey> newkey)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    ByteVector cryptogram;

    std::shared_ptr<DESFireKey> key = std::make_shared<DESFireKey>(*newkey);
    auto oldkey                     = crypto->getKey(0, keyno);

    bool samChangeKey = checkChangeKeySAMKeyStorage(keyno, oldkey, key);

    if (samChangeKey)
    {
        cryptogram = getChangeKeySAMCryptogram(keyno, key);
    }
    else
    {    
        auto oldKeyDiversify = prepareChangeKey(oldkey, keyno);
        auto newKeyDiversify = prepareChangeKey(key, keyno);
        cryptogram = crypto->changeKey_PICC(keyno, oldKeyDiversify, key, newKeyDiversify);
    }

    ByteVector command;
    command.push_back(keyno);
    if (cryptogram.size() > 0)
    {
        command.insert(command.end(), cryptogram.begin(), cryptogram.end());
        transmit(DF_INS_CHANGE_KEY, command);
        crypto->setKey(crypto->d_currentAid, 0, keyno, newkey);
    }
}

ByteVector DESFireISO7816Commands::getFileIDs()
{
    ByteVector result = transmit(DF_INS_GET_FILE_IDS).getData();
    ByteVector files;

    for (size_t i = 0; i < result.size(); ++i)
    {
        files.push_back(result[i]);
    }

    return files;
}

void DESFireISO7816Commands::getKeySettings(DESFireKeySettings &settings,
                                            unsigned char &maxNbKeys)
{
    ByteVector result = transmit(DF_INS_GET_KEY_SETTINGS).getData();

    settings  = static_cast<DESFireKeySettings>(result[0]);
    maxNbKeys = result[1];
}

void DESFireISO7816Commands::changeKeySettings(DESFireKeySettings settings)
{
    unsigned char command[1];
    command[0]            = static_cast<unsigned char>(settings);
    ByteVector cryptogram = getDESFireChip()->getCrypto()->desfireEncrypt(
        ByteVector(command, command + sizeof(command)));
    transmit(DF_INS_CHANGE_KEY_SETTINGS, cryptogram);
}

DESFireCommands::FileSetting DESFireISO7816Commands::getFileSettings(unsigned char fileno)
{
    FileSetting fileSetting = {};
    ByteVector command;
    command.push_back(fileno);

    const ByteVector result = transmit(DF_INS_GET_FILE_SETTINGS, command).getData();

    requireBytes(result, 0, 4);

    std::size_t offset = 0;

    fileSetting.fileType = result[offset++];
    fileSetting.comSett  = result[offset++];

    const std::uint16_t accessRights = readUInt16LE(result, offset);
    fileSetting.accessRights[0] = static_cast<unsigned char>(accessRights & 0xFFU);
    fileSetting.accessRights[1] = static_cast<unsigned char>((accessRights >> 8U) & 0xFFU);

    switch (fileSetting.fileType)
    {
    case 0x00U: // Standard Data File
    case 0x01U: // Backup Data File
        parseDataFile(result, offset, fileSetting.type.dataFile, fileSetting.comSett, true);
        break;

    case 0x02U: // Value File
        parseValueFile(result, offset, fileSetting.type.valueFile, fileSetting.comSett);
        break;

    case 0x03U: // Linear Record File
    case 0x04U: // Cyclic Record File
        parseRecordFile(result, offset, fileSetting.type.recordFile, fileSetting.comSett);
        break;

    case 0x05U: // Transaction MAC File
        parseTransactionMacFile(result, offset, fileSetting.type.transactionMacFile, fileSetting.comSett);
        break;

    default:
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Invalid GetFileSettings response : unsupported file type.");
    }

    /*
     * A valid response must be consumed completely.
     * Trailing bytes would make malformed or incorrectly interpreted responses indistinguishable from valid responses.
     */
    if (offset != result.size())
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Invalid GetFileSettings response : unexpected trailing data.");

    return fileSetting;
}

ByteVector DESFireISO7816Commands::handleReadData(unsigned char err,
                                                  const ByteVector &firstMsg,
                                                  unsigned int length,
                                                  EncryptionMode mode)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    ByteVector ret, data;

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
            if (mode == CM_MAC)
            {
                crypto->initBuf();
            }
        }
    }

    while (err == DF_INS_ADDITIONAL_FRAME)
    {
        if (mode == CM_MAC)
        {
            if (!crypto->verifyMAC(false, data))
            {
                THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                         "MAC data doesn't match.");
            }
        }

        auto result = transmit(DF_INS_ADDITIONAL_FRAME);
        err         = result.getSW2();
        data        = result.getData();

        if (mode == CM_ENCRYPT)
        {
            crypto->appendDecipherData(data);
        }
        else
        {
            ret.insert(ret.end(), data.begin(), data.end());
        }
    }

    switch (mode)
    {
    case CM_PLAIN: {
    }
    break;

    case CM_MAC:
    {
        if (!crypto->verifyMAC(true, data))
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "MAC data doesn't match.");
        }
        ret.resize(ret.size() - 4);
    }
    break;
    case CM_ENCRYPT: { ret = crypto->desfireDecrypt(length);
    }
    break;
    case CM_UNKNOWN: {
    }
    break;
    }

    return ret;
}

void DESFireISO7816Commands::handleWriteData(unsigned char cmd,
                                             const ByteVector &parameters,
                                             const ByteVector &data, EncryptionMode mode)
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();

    crypto->initBuf();

    ByteVector cmdBuffer;
    cmdBuffer.insert(cmdBuffer.end(), parameters.begin(), parameters.end());

    switch (mode)
    {
    case CM_PLAIN: { cmdBuffer.insert(cmdBuffer.end(), data.begin(), data.end());
    }
    break;

    case CM_MAC:
    {
        ByteVector mac = crypto->generateMAC(cmd, data);
        cmdBuffer.insert(cmdBuffer.end(), data.begin(), data.end());
        cmdBuffer.insert(cmdBuffer.end(), mac.begin(), mac.end());
    }
    break;

    case CM_ENCRYPT:
    {
        auto edata = crypto->desfireEncrypt(data);
        cmdBuffer.insert(cmdBuffer.end(), edata.begin(), edata.end());
    }
    break;

    default: THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Unknown crypto mode.");
    }

    unsigned char err;
    size_t pos = 0;
    do
    {
        // Send the data little by little
        size_t pkSize = ((cmdBuffer.size() - pos) >= (DESFIRE_CLEAR_DATA_LENGTH_CHUNK))
                            ? (DESFIRE_CLEAR_DATA_LENGTH_CHUNK)
                            : (cmdBuffer.size() - pos);

        auto command =
            ByteVector(cmdBuffer.begin() + pos, cmdBuffer.begin() + pos + pkSize);

        if (command.size() == 0)
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "Data requested but no more data to send.");

        auto result = transmit(pos == 0 ? cmd : DF_INS_ADDITIONAL_FRAME, command);

        err = result.getSW2();
        pos += pkSize;
    } while (err == DF_INS_ADDITIONAL_FRAME);

    if (err != 0x00)
    {
        std::ostringstream message; // Same text as the former "Unknown error: %x"
        message << "Unknown error: " << std::hex << static_cast<unsigned int>(err);
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, message.str());
    }
}

void DESFireISO7816Commands::changeFileSettings(unsigned char fileno,
                                                EncryptionMode comSettings,
                                                const DESFireAccessRights &accessRights,
                                                bool plain)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);

    if (!plain)
    {
        ByteVector param;
        param.push_back(DF_INS_CHANGE_FILE_SETTINGS);
        param.push_back(static_cast<unsigned char>(fileno));
        command = getDESFireChip()->getCrypto()->desfireEncrypt(command, param);
    }
    unsigned char fc = static_cast<unsigned char>(fileno);
    command.insert(command.begin(), &fc, &fc + 1);

    transmit(DF_INS_CHANGE_FILE_SETTINGS, command);
}

void DESFireISO7816Commands::createStdDataFile(unsigned char fileno,
                                               EncryptionMode comSettings,
                                               const DESFireAccessRights &accessRights,
                                               unsigned int fileSize)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(fileno);
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    command.push_back(static_cast<unsigned char>(fileSize & 0xff));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned short>(fileSize & 0xff00) >> 8));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned int>(fileSize & 0xff0000) >> 16));

    transmit(DF_INS_CREATE_STD_DATA_FILE, command);
}

void DESFireISO7816Commands::createBackupFile(unsigned char fileno,
                                              EncryptionMode comSettings,
                                              const DESFireAccessRights &accessRights,
                                              unsigned int fileSize)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(fileno);
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    command.push_back(static_cast<unsigned char>(fileSize & 0xff));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned short>(fileSize & 0xff00) >> 8));
    command.push_back(
        static_cast<unsigned char>(static_cast<unsigned int>(fileSize & 0xff0000) >> 16));

    transmit(DF_INS_CREATE_BACKUP_DATA_FILE, command);
}

void DESFireISO7816Commands::createValueFile(unsigned char fileno,
                                             EncryptionMode comSettings,
                                             const DESFireAccessRights &accessRights,
                                             int32_t lowerLimit,
                                             int32_t upperLimit, int32_t value,
                                             bool limitedCreditEnabled)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(fileno);
    command.push_back(static_cast<unsigned char>(comSettings));
    BufferHelper::setUShort(command, ar);
    BufferHelper::setInt32(command, static_cast<int>(lowerLimit));
    BufferHelper::setInt32(command, static_cast<int>(upperLimit));
    BufferHelper::setInt32(command, value);
    command.push_back(limitedCreditEnabled ? 0x01 : 0x00);

    transmit(DF_INS_CREATE_VALUE_FILE, command);
}

void DESFireISO7816Commands::createLinearRecordFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, unsigned int fileSize,
    unsigned int maxNumberOfRecords)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(fileno);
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

void DESFireISO7816Commands::createCyclicRecordFile(
    unsigned char fileno, EncryptionMode comSettings,
    const DESFireAccessRights &accessRights, unsigned int fileSize,
    unsigned int maxNumberOfRecords)
{
    ByteVector command;
    short ar = AccessRightsInMemory(accessRights);

    command.push_back(static_cast<unsigned char>(fileno));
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

void DESFireISO7816Commands::deleteFile(unsigned char fileno)
{
    ByteVector command;

    command.push_back(fileno);

    transmit(DF_INS_DELETE_FILE, command);
}

ByteVector DESFireISO7816Commands::readData(unsigned char fileno, unsigned int offset,
                                            unsigned int length, EncryptionMode mode)
{
    ByteVector ret;

    // Currently we have some problems to read more than 253 bytes with an Omnikey Reader.
    // So the read command is separated to some commands, 8 bytes aligned.

    for (size_t i = 0; i < length; i += 248)
    {
        ByteVector command;
        command.push_back(fileno);
        size_t trunloffset = offset + i;
        size_t trunklength = ((length - i) > 248) ? 248 : (length - i);
        command.push_back(static_cast<unsigned char>(trunloffset & 0xff));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned short>(trunloffset & 0xff00) >> 8));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned int>(trunloffset & 0xff0000) >> 16));
        command.push_back(static_cast<unsigned char>(trunklength & 0xff));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned short>(trunklength & 0xff00) >> 8));
        command.push_back(static_cast<unsigned char>(
            static_cast<unsigned int>(trunklength & 0xff0000) >> 16));

        auto result = transmit(DF_INS_READ_DATA, command);
        result = ISO7816Response(handleReadData(result.getSW2(), result.getData(),
                                static_cast<unsigned int>(trunklength), mode));
        ret.insert(ret.end(), result.getData().begin(), result.getData().end());
    }

    return ret;
}

void DESFireISO7816Commands::writeData(unsigned char fileno, unsigned int offset,
                                       const ByteVector &data, EncryptionMode mode)
{
    ByteVector parameters(7);
    parameters[0] = static_cast<unsigned char>(fileno);
    parameters[1] = static_cast<unsigned char>(offset & 0xff);
    parameters[2] =
        static_cast<unsigned char>(static_cast<unsigned short>(offset & 0xff00) >> 8);
    parameters[3] =
        static_cast<unsigned char>(static_cast<unsigned int>(offset & 0xff0000) >> 16);
    parameters[4] = static_cast<unsigned char>(data.size() & 0xff);
    parameters[5] = static_cast<unsigned char>(
        static_cast<unsigned short>(data.size() & 0xff00) >> 8);
    parameters[6] = static_cast<unsigned char>(
        static_cast<unsigned int>(data.size() & 0xff0000) >> 16);

    handleWriteData(DF_INS_WRITE_DATA, parameters, data, mode);
}

int32_t DESFireISO7816Commands::getValue(unsigned char fileno, EncryptionMode mode)
{
    ByteVector command;
    command.push_back(fileno);

    auto result = transmit(DF_INS_GET_VALUE, command);
    auto data = handleReadData(result.getSW2(), result.getData(), 4, mode);

    if (data.size() >= 4)
    {
        size_t offset = 0;
        return BufferHelper::getInt32(data, offset);
    }
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "DESFireISO7816Commands getValue did not return enough data");
}

void DESFireISO7816Commands::updateValueFile(unsigned char instruction,
                                             unsigned char fileno, std::uint32_t value,
                                             EncryptionMode mode)
{
    ByteVector parameters(1, fileno);
    ByteVector data(4);
    
    data[0] = static_cast<std::uint8_t>(value & 0xFFU);
    data[1] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    data[2] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    data[3] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);

    handleWriteData(instruction, parameters, data, mode);
}

void DESFireISO7816Commands::credit(unsigned char fileno, unsigned int value,
                                    EncryptionMode mode)
{
    updateValueFile(DF_INS_CREDIT, fileno, static_cast<std::uint32_t>(value), mode);
}

void DESFireISO7816Commands::debit(unsigned char fileno, unsigned int value,
                                   EncryptionMode mode)
{
    updateValueFile(DF_INS_DEBIT, fileno, static_cast<std::uint32_t>(value), mode);
}

void DESFireISO7816Commands::limitedCredit(unsigned char fileno, int32_t value,
                                           EncryptionMode mode)
{
    updateValueFile(DF_INS_LIMITED_CREDIT, fileno, static_cast<std::uint32_t>(value), mode);
}

void DESFireISO7816Commands::writeRecord(unsigned char fileno, unsigned int offset,
                                         const ByteVector &data, EncryptionMode mode)
{
    ByteVector parameters(7);

    parameters[0] = fileno;

    unsigned char encoded[3];

    writeUInt24LE(encoded, offset);
    std::copy(std::begin(encoded), std::end(encoded), parameters.begin() + 1);

    writeUInt24LE(encoded, static_cast<std::uint32_t>(data.size()));
    std::copy(std::begin(encoded), std::end(encoded), parameters.begin() + 4);

    handleWriteData(DF_INS_WRITE_RECORD, parameters, data, mode);
}

ByteVector DESFireISO7816Commands::readRecords(unsigned char fileno, unsigned int offset,
                                               unsigned int length, EncryptionMode mode)
{
    ByteVector command(7);

    command[0] = fileno;

    unsigned char encoded[3];

    writeUInt24LE(encoded, offset);
    std::copy(std::begin(encoded), std::end(encoded), command.begin() + 1);

    writeUInt24LE(encoded, length);
    std::copy(std::begin(encoded), std::end(encoded), command.begin() + 4);

    auto result = transmit(DF_INS_READ_RECORDS, command);

    return handleReadData(result.getSW2(), result.getData(), length, mode);
}

void DESFireISO7816Commands::clearRecordFile(unsigned char fileno)
{
    ByteVector command;
    command.push_back(fileno);

    transmit(DF_INS_CLEAR_RECORD_FILE, command);
}

void DESFireISO7816Commands::commitTransaction()
{
    transmit(DF_COMMIT_TRANSACTION);
}

void DESFireISO7816Commands::abortTransaction()
{
    transmit(DF_INS_ABORT_TRANSACTION);
}

void DESFireISO7816Commands::authenticate(unsigned char keyno)
{
    std::shared_ptr<DESFireKey> key = getDESFireChip()->getCrypto()->getKey(0, keyno);
    authenticate(keyno, key);
}

void DESFireISO7816Commands::getKeyFromSAM(std::shared_ptr<DESFireKey> key,
                                           ByteVector diversify) const
{
    auto samKeyStorage = std::dynamic_pointer_cast<SAMKeyStorage>(key->getKeyStorage());

    const auto samChip = samKeyStorage ? getSAMChip(samKeyStorage->getContextName()) : nullptr;
    if (!samChip || !samKeyStorage->getDumpKey() ||
        (samChip->getCardType() != "SAM_AV2" && samChip->getCardType() != "SAM_AV3"))
        THROW_EXCEPTION_WITH_LOG(
            LibLogicalAccessException,
            "SAMKeyStorage Dump option can only be used with SAM AV2/AV3.");

    if (key->getKeyDiversification() &&
        !std::dynamic_pointer_cast<NXPAV2KeyDiversification>(
            key->getKeyDiversification()))
        diversify.clear(); // We ignore diversification if wrong type
    key->setData(
        std::dynamic_pointer_cast<SAMAV2Commands<KeyEntryAV2Information, SETAV2>>(
            samChip->getCommands())
            ->dumpSecretKey(samKeyStorage->getKeySlot(), key->getKeyVersion(),
                            diversify));
    key->setKeyStorage(std::make_shared<ComputerMemoryKeyStorage>());

    // Clear diversification since already done
    if (key->getKeyDiversification() &&
        std::dynamic_pointer_cast<NXPAV2KeyDiversification>(key->getKeyDiversification()))
        key->setKeyDiversification(nullptr);
}

void DESFireISO7816Commands::authenticate_crypto_finalize(std::shared_ptr<DESFireKey> key, CryptoMethod cm) const
{
    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    if (key)
    {
        if (key->getKeyType() == DF_KEY_3K3DES || key->getKeyType() == DF_KEY_DES)
            crypto->d_cipher.reset(new openssl::DESCipher());
        else
            crypto->d_cipher.reset(new openssl::AESCipher());
        
        crypto->d_lastIV.clear();
        crypto->d_lastIV.resize(crypto->d_cipher->getBlockSize(), 0x00);
    }
    
    crypto->d_auth_method = cm;
    crypto->d_mac_size = (cm == CM_LEGACY) ? 4 : 8;
}

void DESFireISO7816Commands::authenticate(unsigned char keyno,
                                          std::shared_ptr<DESFireKey> currentKey)
{
    ByteVector command;

    std::shared_ptr<DESFireCrypto> crypto = getDESFireChip()->getCrypto();
    if (!currentKey)
    {
        currentKey = crypto->getDefaultKey(DF_KEY_DES);
    }
    const DESFireKeyAuthentication::Exchange exchange =
        [this](std::uint8_t instruction, const ByteVector &data) {
            return DESFireISO7816Commands::transmit(instruction, data);
        };
    if (authenticateWithKeyStorage(
            DESFireAuthenticationMode::Legacy, keyno, currentKey, exchange, nullptr))
        return;
    std::shared_ptr<DESFireKey> key = std::make_shared<DESFireKey>(*currentKey);

    auto diversify = getKeyInformations(key, keyno);

    crypto->setKey(crypto->d_currentAid, 0, keyno, key);

    command.push_back(keyno);

    auto result = DESFireISO7816Commands::transmit(DF_INS_AUTHENTICATE, command);
    if (result.getSW2() == DF_INS_ADDITIONAL_FRAME && result.getData().size() >= 8)
    {
        ByteVector rndAB = crypto->authenticate_PICC1(keyno, diversify, result.getData());
        result = DESFireISO7816Commands::transmit(DF_INS_ADDITIONAL_FRAME, rndAB);
        if (result.getData().size() < 8)
        {
            THROW_EXCEPTION_WITH_LOG(CardException, "DESFire authentication P2 failed: wrong length.");
        }
        crypto->authenticate_PICC2(keyno, result.getData());
    }
    else
        THROW_EXCEPTION_WITH_LOG(CardException, "DESFire authentication P1 failed.");
}

ISO7816Response DESFireISO7816Commands::transmit(unsigned char cmd, unsigned char lc)
{
    return transmit(cmd, ByteVector(), lc, true);
}

ISO7816Response DESFireISO7816Commands::transmit(unsigned char cmd,
                                                 const ByteVector &data, unsigned char lc,
                                                 bool forceLc)
{
    try
    {
        if (data.size())
        {
            return getISO7816ReaderCardAdapter()->sendAPDUCommand(
                DF_CLA_ISO_WRAP, cmd, 0x00, 0x00, static_cast<unsigned char>(data.size()), data, 0x00);
        }
        if (forceLc)
        {
            return getISO7816ReaderCardAdapter()->sendAPDUCommand(DF_CLA_ISO_WRAP, cmd, 0x00, 0x00, lc, 0x00);
        }

        return getISO7816ReaderCardAdapter()->sendAPDUCommand(DF_CLA_ISO_WRAP, cmd, 0x00, 0x00, 0x00);
    }
    catch (...)
    {
        onCardCommandFailed();
        throw;
    }
}

void DESFireISO7816Commands::setChip(std::shared_ptr<Chip> chip)
{
    DESFireCommands::setChip(chip);
    getDESFireChip()->getCrypto()->setCryptoContext(chip->getChipIdentifier());
}
}

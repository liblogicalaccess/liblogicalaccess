/**
 * \file desfireev2commands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief DESFire EV2 commands.
 */

#ifndef LOGICALACCESS_DESFIREEV2COMMANDS_HPP
#define LOGICALACCESS_DESFIREEV2COMMANDS_HPP

#include <logicalaccess/plugins/cards/desfire/desfireev1commands.hpp>
#include <logicalaccess/plugins/cards/desfire/transactioncommon.hpp>

#include <cstdint>

namespace logicalaccess
{
#ifndef DFEV2_INS
#define DFEV2_INS
#define DFEV2_INS_CHANGEKEY_EV2 0xC6
#define DFEV2_INS_AUTHENTICATE_EV2_FIRST 0x71
#define DFEV2_INS_GET_CARD_UID 0x51
#define DFEV2_INS_INITIALIZEKEYSET 0x56
#define DFEV2_INS_ROLLKEYSET 0x55
#define DFEV2_INS_FINALIZEKEYSET 0x57
#define DFEV2_INS_CHANGEKEYEV2 0xC6
#define DFEV2_INS_CREATE_TRANSACTION_MAC_FILE 0xCE
#define DFEV2_INS_CREATE_DELEGATED_APPLICATION 0xC9
#define DFEV2_INS_COMMIT_READERID 0xC8
#define DFEV2_INS_RESTORE_TRANSFER 0xB1
#define DFEV2_INS_READ_SIG 0x3C
// Prepare Proximity Check
#define DFEV2_INS_PREPARE_PC 0xF0
// ProximityCheck data exchange
#define DFEV2_INS_PROXIMITY_CHECK 0xF2
// ProximityCheck validation
#define DFEV2_INS_VERIFY_PC 0xFD
#define DFEV2_PROXIMITY_CHECK_KEY_NO 0x21

#endif

enum class TransactionMACState
{
    Disabled,
    Active
};

struct TransactionMACFileData
{
    TransactionManagement::TransactionCounter tmc{};
    TransactionManagement::TransactionMACValue tmv{};
};

struct TransactionSignatureFileData
{
    TransactionManagement::TransactionCounter tmc{};
    TransactionManagement::TransactionSignatureValue tsv{};
};

struct CommitTransactionResult
{
    enum class Type
    {
        NoCredential,
        MAC,
        Signature
    };

    Type type = Type::NoCredential;

    // The card answered 0x0C : no backup file change and an empty TMI, nothing was committed (type is NoCredential)
    bool noChanges = false;

    TransactionMACFileData mac{};
    TransactionSignatureFileData signature{};
};

class DESFireEV2Chip;

/**
 * \brief The DESFire EV2 base commands class.
 */
class LLA_CARDS_DESFIRE_API DESFireEV2Commands : public ICommands
{
  public:
    virtual void changeKeyEV2(uint8_t keyset, uint8_t keyno,
                              std::shared_ptr<DESFireKey> key) = 0;

    virtual void authenticateEV2First(uint8_t keyno, std::shared_ptr<DESFireKey> key) = 0;

    virtual void createApplication(
        unsigned int aid, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) = 0;

    virtual void createDelegatedApplication(
        std::pair<ByteVector, ByteVector> damInfo, unsigned int aid,
        unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
        unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) = 0;

    virtual std::pair<ByteVector, ByteVector> createDAMChallenge(
        std::shared_ptr<DESFireKey> DAMMACKey, std::shared_ptr<DESFireKey> DAMENCKey,
        std::shared_ptr<DESFireKey> DAMDefaultKey, unsigned int aid,
        unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
        unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) = 0;

    virtual void initializeKeySet(uint8_t keySetNo, DESFireKeyType keySetType) = 0;

    virtual void rollKeySet(uint8_t keySetNo) = 0;

    virtual void finalizeKeySet(uint8_t keySetNo, uint8_t keySetVersion) = 0;

    virtual void createStdDataFile(unsigned char fileno, EncryptionMode comSettings,
                                   const DESFireAccessRights &accessRights,
                                   unsigned int fileSize,
                                   unsigned short isoFID,
                                   bool multiAccessRights) = 0;

    virtual void createBackupFile(unsigned char fileno, EncryptionMode comSettings,
                                  const DESFireAccessRights &accessRights,
                                  unsigned int fileSize,
                                  unsigned short isoFID,
                                  bool multiAccessRights) = 0;

    virtual void createLinearRecordFile(unsigned char fileno, EncryptionMode comSettings,
                                        const DESFireAccessRights &accessRights,
                                        unsigned int fileSize,
                                        unsigned int maxNumberOfRecords,
                                        unsigned short isoFID,
                                        bool multiAccessRights) = 0;

    virtual void createCyclicRecordFile(unsigned char fileno, EncryptionMode comSettings,
                                        const DESFireAccessRights &accessRights,
                                        unsigned int fileSize,
                                        unsigned int maxNumberOfRecords,
                                        unsigned short isoFID,
                                        bool multiAccessRights) = 0;

    virtual void createTransactionMACFile(unsigned char fileno,
                                          EncryptionMode comSettings,
                                          const DESFireAccessRights &accessRights,
                                          std::shared_ptr<DESFireKey> tmkey) = 0;

    virtual ByteVector getKeyVersion(uint8_t keysetno, uint8_t keyno) = 0;

    virtual void setConfiguration(bool formatCardEnabled, bool randomIdEnabled,
                                  bool PCMandatoryEnabled,
                                  bool AuthVCMandatoryEnabled) = 0;

    virtual void setConfiguration(uint8_t sak1, uint8_t sak2) = 0;

    virtual void setConfiguration(bool D40SecureMessagingEnabled,
                                  bool EV1SecureMessagingEnabled,
                                  bool EV2ChainedWritingEnabled) = 0;

    virtual void setConfigurationPDCap(uint8_t pdcap1_2, uint8_t pdcap2_5,
                                       uint8_t pdcap2_6) = 0;

    virtual void setConfiguration(ByteVector DAMMAC, ByteVector ISODFNameOrVCIID) = 0;

    virtual void changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                                    std::vector<DESFireAccessRights> accessRights) = 0;

    /**
     * Perform proximity check.
     *
     * This encompass the 3 DESFire commands.
     *    + PreparePC
     *    + ProximityCheck
     *    + VerifyPC
     *
     * @param key The VCProximity key. If null, will try to get the corresponding
     * configured key from the associated crypto object.
     * @param chunk_size Number of byte to send in each ProximityCheck command.
     *        Since we send 8 bytes, this value must be either 1, 2 or 4.
     *        todo: EV2 supports any chunk size. Maybe we could accept a vector<int> defining each chunk size ?
     * // Todo maybe add a user-defined timing parameter.
     */
    virtual void proximityCheck(std::shared_ptr<DESFireKey> key, uint8_t chunk_size) = 0;

    virtual void selectApplication(unsigned int aid)                     = 0;
    virtual void selectApplication(unsigned int aid1, unsigned int aid2) = 0;

     /**
     * \brief Commit the transaction.
     * \param return_tmac True to return the new Transaction MAC counter and value, false otherwise.
     */
    virtual CommitTransactionResult commitTransaction(bool return_tmac) = 0;

    /**
     * Read and decode Transaction MAC file contents.
     *
     * The file must be configured and readable under the current
     * application's access rights.
     */
    virtual TransactionMACFileData readTransactionMacFile(unsigned char fileno) = 0;
    // TODO Should call getFileSettings(fileno) and verify that the file type is TransactionMAC

    virtual ByteVector commitReaderID(ByteVector readerid) = 0;

    virtual void restoreTransfer(unsigned char target_fileno, unsigned char source_fileno) = 0;

    virtual ByteVector readSignature(unsigned char address = 0x00) = 0;

    virtual bool performECCOriginalityCheck() = 0;

    [[nodiscard]] virtual std::uint32_t decodeTransactionMACCounter(const CommitTransactionResult &result) = 0;

    [[nodiscard]] virtual std::uint32_t decodeTransactionCounter(const TransactionManagement::TransactionCounter &tmc) = 0;

    virtual void configureTransactionMAC(const ByteVector &applicationTMACKey, const ByteVector &uid,
                                         unsigned char transactionMACFileNo) = 0;

    virtual void resetTransactionMACInput() = 0;

    virtual ByteVector getTransactionMACInput() const = 0;

    [[nodiscard]] virtual bool verifyTransactionMAC(const TransactionMACFileData &committed) const = 0;

    /**
     * \brief Retrieves the card UID.
     *
     * Requires a successful authentication with a key authorized to perform this operation.
     *
     * Communication mode is always CommMode.Full.
     * 
     * Supported UID lengths depend on the DESFire generation.
     *
     * \return The card UID
     *
     * \throws LibLogicalAccessException if the command fails, authentication is insufficient, or invalid response format
     */
    virtual ByteVector getCardUID() = 0;

  private:
    std::shared_ptr<DESFireEV2Chip> getDESFireEV2Chip() const;
};
} // namespace logicalaccess

#endif /* LOGICALACCESS_DESFIREEV2COMMANDS_HPP */
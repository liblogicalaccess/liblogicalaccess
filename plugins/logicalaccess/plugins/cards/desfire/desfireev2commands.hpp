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

/**
 * \brief Whether the library records the transaction input, see configureTransactionMAC().
 */
enum class TransactionMACState
{
    Disabled,
    Active
};

/**
 * \brief The content of a Transaction MAC file: the counter and the MAC of the last transaction.
 */
struct TransactionMACFileData
{
    TransactionManagement::TransactionCounter tmc{};
    TransactionManagement::TransactionMACValue tmv{};
};

/**
 * \brief Same as TransactionMACFileData, with a signature (DUOX only).
 */
struct TransactionSignatureFileData
{
    TransactionManagement::TransactionCounter tmc{};
    TransactionManagement::TransactionSignatureValue tsv{};
};

/**
 * \brief The answer to a CommitTransaction. The type tells which of mac or signature is set.
 */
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
    /**
     * \brief Change a key of any key set of the application.
     * \param keyset The key set. 0 is the active one: this is then the same as changeKey().
     * \param keyno The key number.
     * \param key The new key.
     * The current value of the key must be known, unless it is the one used to authenticate: it is
     * read from the keys of the DESFireCrypto of the chip.
     */
    virtual void changeKeyEV2(uint8_t keyset, uint8_t keyno,
                              std::shared_ptr<DESFireKey> key) = 0;

    /**
     * \brief Authenticate with an AES key, and start the EV2 secure messaging.
     * \param keyno The key number.
     * \param key The key, or null for the default one (zeros).
     */
    virtual void authenticateEV2First(uint8_t keyno, std::shared_ptr<DESFireKey> key) = 0;

    /**
     * \brief Create an application. The PICC level must be selected.
     * \param aid The application identifier.
     * \param settings The key settings.
     * \param maxNbKeys The number of keys.
     * \param cryptoMethod The type of the keys.
     * \param fidSupported Whether the files have an ISO file identifier.
     * \param isoFID The ISO file identifier of the application, if any.
     * \param isoDFName The ISO name of the application (DF name), if any.
     * \param numberKeySets The number of key sets in addition to the active one. The parameters that
     * follow only matter if it is not 0.
     * \param maxKeySize The size of the largest key of the key sets: 16 or 24 bytes, or 0 to choose it
     * from cryptoMethod.
     * \param actualkeySetVersion The version of the active key set.
     * \param rollkeyno The key that allows rollKeySet().
     * \param specificCapabilityData Whether the application has its own capability data.
     * \param specificVCKeys Whether the application has its own virtual card keys.
     */
    virtual void createApplication(
        unsigned int aid, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) = 0;

    /**
     * \brief Create an application with the agreement of the card issuer, given by createDAMChallenge(),
     * but without the PICC master key (delegated application management).
     * \param damInfo The result of createDAMChallenge(), called with the same parameters.
     * \param aid The application identifier.
     * \param DAMSlotNo The slot of the card to use.
     * \param DAMSlotVersion The version of the slot.
     * \param quotatLimit The memory the application can use, in blocks of 32 bytes.
     * \param settings,maxNbKeys,cryptoMethod,fidSupported,isoFID,isoDFName,numberKeySets,maxKeySize,actualkeySetVersion,rollkeyno,specificCapabilityData,specificVCKeys
     * See createApplication().
     */
    virtual void createDelegatedApplication(
        std::pair<ByteVector, ByteVector> damInfo, unsigned int aid,
        unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
        unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) = 0;

    /**
     * \brief Compute what allows someone else to create an application. This is done by the card issuer,
     * without the card.
     * \param DAMMACKey The DAM MAC key of the card.
     * \param DAMENCKey The DAM encryption key of the card.
     * \param DAMDefaultKey The initial value of the keys of the application.
     * \return The encrypted default key, and the MAC of the command.
     * \param aid,DAMSlotNo,DAMSlotVersion,quotatLimit See createDelegatedApplication().
     * \param settings,maxNbKeys,cryptoMethod,fidSupported,isoFID,isoDFName,numberKeySets,maxKeySize,actualkeySetVersion,rollkeyno,specificCapabilityData,specificVCKeys
     * See createApplication().
     */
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

    /**
     * \brief Start to prepare a key set, that is not the active one. Its keys must then be set with
     * changeKeyEV2(), before finalizeKeySet().
     * \param keySetNo The key set.
     * \param keySetType The type of its keys.
     */
    virtual void initializeKeySet(uint8_t keySetNo, DESFireKeyType keySetType) = 0;

    /**
     * \brief Make a key set the active one. It must be finalized.
     * \param keySetNo The key set.
     * \warning The current transaction is aborted. Authenticate again with the new keys.
     */
    virtual void rollKeySet(uint8_t keySetNo) = 0;

    /**
     * \brief End the preparation of a key set, which can then be made active with rollKeySet().
     * \param keySetNo The key set.
     * \param keySetVersion The version to give to the key set.
     */
    virtual void finalizeKeySet(uint8_t keySetNo, uint8_t keySetVersion) = 0;

    /**
     * \brief Create a standard data file: what is written is not part of a transaction.
     * \param fileno The file number.
     * \param comSettings The communication mode.
     * \param accessRights The access rights.
     * \param fileSize The size of the file, in bytes.
     * \param isoFID The ISO file identifier, 0 for none.
     * \param multiAccessRights Whether more access rights can be added later, with changeFileSettings().
     */
    virtual void createStdDataFile(unsigned char fileno, EncryptionMode comSettings,
                                   const DESFireAccessRights &accessRights,
                                   unsigned int fileSize,
                                   unsigned short isoFID,
                                   bool multiAccessRights) = 0;

    /**
     * \brief Create a backup data file: what is written is only applied by commitTransaction().
     */
    virtual void createBackupFile(unsigned char fileno, EncryptionMode comSettings,
                                  const DESFireAccessRights &accessRights,
                                  unsigned int fileSize,
                                  unsigned short isoFID,
                                  bool multiAccessRights) = 0;

    /**
     * \brief Create a record file, that can't be written any more once it is full, until it is cleared.
     * \param fileno The file number.
     * \param comSettings The communication mode.
     * \param accessRights The access rights.
     * \param fileSize The size of a record, in bytes.
     * \param maxNumberOfRecords The number of records.
     * \param isoFID The ISO file identifier, 0 for none.
     * \param multiAccessRights See createStdDataFile().
     */
    virtual void createLinearRecordFile(unsigned char fileno, EncryptionMode comSettings,
                                        const DESFireAccessRights &accessRights,
                                        unsigned int fileSize,
                                        unsigned int maxNumberOfRecords,
                                        unsigned short isoFID,
                                        bool multiAccessRights) = 0;

    /**
     * \brief Create a record file, where new records replace the oldest ones once it is full.
     * \param fileno The file number.
     * \param comSettings The communication mode.
     * \param accessRights The access rights.
     * \param fileSize The size of a record, in bytes.
     * \param maxNumberOfRecords The number of records.
     * \param isoFID The ISO file identifier, 0 for none.
     * \param multiAccessRights See createStdDataFile().
     */
    virtual void createCyclicRecordFile(unsigned char fileno, EncryptionMode comSettings,
                                        const DESFireAccessRights &accessRights,
                                        unsigned int fileSize,
                                        unsigned int maxNumberOfRecords,
                                        unsigned short isoFID,
                                        bool multiAccessRights) = 0;

    /**
     * \brief Create the file where the card writes a MAC of each transaction. There can be only one per
     * application, and the current transaction is aborted.
     * \param fileno The file number.
     * \param comSettings The communication mode.
     * \param accessRights The access rights.
     * \param tmkey The key used by the card to compute the MAC: AES, 16 bytes, in computer memory.
     */
    virtual void createTransactionMACFile(unsigned char fileno,
                                          EncryptionMode comSettings,
                                          const DESFireAccessRights &accessRights,
                                          std::shared_ptr<DESFireKey> tmkey) = 0;

    /**
     * \brief Get the version of a key.
     * \param keysetno The key set.
     * \param keyno The key number.
     * \return The version. If both parameters are 0, the versions of all the key sets instead.
     */
    virtual ByteVector getKeyVersion(uint8_t keysetno, uint8_t keyno) = 0;

    /**
     * \brief Configure the card. This needs an authentication with the PICC master key.
     * \param formatCardEnabled False to forbid to format the card.
     * \param randomIdEnabled True to use a random UID.
     * \param PCMandatoryEnabled True to require a proximity check.
     * \param AuthVCMandatoryEnabled True to require an authenticated virtual card selection.
     * \warning Disabling the format and enabling the random UID can't be undone.
     */
    virtual void setConfiguration(bool formatCardEnabled, bool randomIdEnabled,
                                  bool PCMandatoryEnabled,
                                  bool AuthVCMandatoryEnabled) = 0;

    /**
     * \brief Change the SAK, that the card returns when it is selected.
     */
    virtual void setConfiguration(uint8_t sak1, uint8_t sak2) = 0;

    /**
     * \brief Choose the secure messaging modes that can be used.
     * \param D40SecureMessagingEnabled False to refuse the legacy authentication.
     * \param EV1SecureMessagingEnabled False to refuse the EV1 authentications.
     * \param EV2ChainedWritingEnabled False to refuse the chained writing with EV2.
     */
    virtual void setConfiguration(bool D40SecureMessagingEnabled,
                                  bool EV1SecureMessagingEnabled,
                                  bool EV2ChainedWritingEnabled) = 0;

    /**
     * \brief Change the capabilities of the card that are returned by its EV2 authentication (PDCap).
     */
    virtual void setConfigurationPDCap(uint8_t pdcap1_2, uint8_t pdcap2_5,
                                       uint8_t pdcap2_6) = 0;

    /**
     * \brief Change the ISO name of the application, or the virtual card identifier (VCIID) of the card.
     * \param DAMMAC The MAC of the card issuer, 8 bytes, for a delegated application. Empty otherwise.
     * \param ISODFNameOrVCIID The new value, 1 to 16 bytes.
     */
    virtual void setConfiguration(ByteVector DAMMAC, ByteVector ISODFNameOrVCIID) = 0;

    /**
     * \brief Change the communication mode and the access rights of a file.
     * \param fileno The file number.
     * \param comSettings The communication mode.
     * \param accessRights The access rights, 8 at most. More than one needs a file created with
     * multiAccessRights.
     */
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
    /**
     * \brief Select two applications.
     * \warning This is not implemented yet: only aid1 is selected.
     */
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

    /**
     * \brief Add the identity of the reader to the Transaction MAC, before commitTransaction().
     * \param readerid The identity, 16 bytes.
     * \return The encrypted identity of the reader that did the previous transaction, or an empty
     * buffer if the card doesn't give it.
     */
    virtual ByteVector commitReaderID(ByteVector readerid) = 0;

    /**
     * \brief Copy the value of a value file to another one. It is applied by commitTransaction().
     * \param target_fileno The file to change.
     * \param source_fileno The file to read.
     */
    virtual void restoreTransfer(unsigned char target_fileno, unsigned char source_fileno) = 0;

    /**
     * \brief Read the signature of the UID, made by NXP. See performECCOriginalityCheck().
     */
    virtual ByteVector readSignature(unsigned char address = 0x00) = 0;

    /**
     * \brief Check the signature of the UID with the public key of NXP.
     * \return True if this is an original DESFire EV2 card.
     */
    virtual bool performECCOriginalityCheck() = 0;

    /**
     * \brief Get the transaction counter as a number.
     * \throw LibLogicalAccessException if the result contains no Transaction MAC.
     */
    [[nodiscard]] virtual std::uint32_t decodeTransactionMACCounter(const CommitTransactionResult &result) = 0;

    /**
     * \brief Get a transaction counter as a number.
     */
    [[nodiscard]] virtual std::uint32_t decodeTransactionCounter(const TransactionManagement::TransactionCounter &tmc) = 0;

    /**
     * \brief Record what is read and written from now on, to check the Transaction MAC of the card with
     * verifyTransactionMAC().
     * This is lost when another application is selected.
     * \param applicationTMACKey The key of the Transaction MAC file, AES 16 bytes.
     * \param uid The real UID of the card, 7 bytes, even if it uses a random one.
     * \param transactionMACFileNo The Transaction MAC file.
     */
    virtual void configureTransactionMAC(const ByteVector &applicationTMACKey, const ByteVector &uid,
                                         unsigned char transactionMACFileNo) = 0;

    /**
     * \brief Forget what was recorded for the current transaction.
     * \throw LibLogicalAccessException if configureTransactionMAC() was not called.
     */
    virtual void resetTransactionMACInput() = 0;

    /**
     * \brief Get what was recorded for the current transaction.
     */
    virtual ByteVector getTransactionMACInput() const = 0;

    /**
     * \brief Check the MAC of the last transaction that was committed.
     * \param committed The value returned by commitTransaction(), or read from the file.
     * \return Whether the MAC matches what was recorded.
     * \throw LibLogicalAccessException if configureTransactionMAC() was not called, or if no transaction was
     * committed since.
     */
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
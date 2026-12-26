#pragma once

#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>

#include <logicalaccess/plugins/cards/desfire/transactionmacinput.hpp>
#include <logicalaccess/plugins/cards/desfire/transactionmaccrypto.hpp>

#include <cstdint>

namespace logicalaccess
{

enum class GetCardUIDPolicy
{
    DESFireEV2,
    DESFireEV3,
    DUOX
};

#define CMD_DESFIREEV2ISO7816 "DESFireEV2ISO7816"

class LLA_READERS_ISO7816_API DESFireEV2ISO7816Commands
    : public DESFireEV1ISO7816Commands
#ifndef SWIG
      ,
      public DESFireEV2Commands
#endif
{
  public:
    DESFireEV2ISO7816Commands();

    explicit DESFireEV2ISO7816Commands(const std::string &cmd_type);

    /**
     * \brief Wipes the Transaction MAC application key from memory.
     */
    ~DESFireEV2ISO7816Commands() override;


    void changeKeyEV2(uint8_t keyset, uint8_t keyno,
                      std::shared_ptr<DESFireKey> key) override;

    void authenticateEV2First(uint8_t keyno, std::shared_ptr<DESFireKey> key) override;

    /**
     * \brief Authenticate, given a key number.
     * \param keyno The key number.
     * \param key The key.
     */
    void authenticate(unsigned char keyno, std::shared_ptr<DESFireKey> key) override;

    void changeKey(unsigned char keyno, std::shared_ptr<DESFireKey> newkey) override;

    void createApplication(
        unsigned int aid, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) override;

    void createDelegatedApplication(
        std::pair<ByteVector, ByteVector> damInfo, unsigned int aid,
        unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
        unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) override;

    std::pair<ByteVector, ByteVector> createDAMChallenge(
        std::shared_ptr<DESFireKey> DAMMACKey, std::shared_ptr<DESFireKey> DAMENCKey,
        std::shared_ptr<DESFireKey> DAMDefaultKey, unsigned int aid,
        unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
        unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported = FIDS_NO_ISO_FID,
        unsigned short isoFID = 0x00, ByteVector isoDFName = ByteVector(),
        unsigned char numberKeySets = 0, unsigned char maxKeySize = 0,
        unsigned char actualkeySetVersion = 0, unsigned char rollkeyno = 0,
        bool specificCapabilityData = false, bool specificVCKeys = false) override;

    void initializeKeySet(uint8_t keySetNo, DESFireKeyType keySetType) override;

    void rollKeySet(uint8_t keySetNo) override;

    void finalizeKeySet(uint8_t keySetNo, uint8_t keySetVersion) override;

    /**
     * \brief Change file settings of a specific file in the current application.
     * \param fileno The file number
     * \param comSettings The file communication setting
     * \param accessRights The file access rights
     */
    void changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                            std::vector<DESFireAccessRights> accessRights) override;

    void createStdDataFile(unsigned char fileno, EncryptionMode comSettings,
                                   const DESFireAccessRights &accessRights,
                                   unsigned int fileSize, unsigned short isoFID,
                                   bool multiAccessRights) override;

    void createBackupFile(unsigned char fileno, EncryptionMode comSettings,
                                  const DESFireAccessRights &accessRights,
                                  unsigned int fileSize, unsigned short isoFID,
                                  bool multiAccessRights) override;

    void createLinearRecordFile(unsigned char fileno, EncryptionMode comSettings,
                                        const DESFireAccessRights &accessRights,
                                        unsigned int fileSize,
                                        unsigned int maxNumberOfRecords,
                                        unsigned short isoFID, bool multiAccessRights) override;

    void createCyclicRecordFile(unsigned char fileno, EncryptionMode comSettings,
                                        const DESFireAccessRights &accessRights,
                                        unsigned int fileSize,
                                        unsigned int maxNumberOfRecords,
                                        unsigned short isoFID, bool multiAccessRights) override;

    void createTransactionMACFile(unsigned char fileno, EncryptionMode comSettings,
                                  const DESFireAccessRights &accessRights,
                                  std::shared_ptr<DESFireKey> tmkey) override;

    ByteVector getKeyVersion(uint8_t keysetno, uint8_t keyno) override;

    void setConfiguration(bool formatCardEnabled, bool randomIdEnabled,
                          bool PCMandatoryEnabled, bool AuthVCMandatoryEnabled) override;

    void setConfiguration(uint8_t sak1, uint8_t sak2) override;

    void setConfiguration(bool D40SecureMessagingEnabled, bool EV1SecureMessagingEnabled,
                          bool EV2ChainedWritingEnabled) override;

    void setConfigurationPDCap(uint8_t pdcap1_2, uint8_t pdcap2_5, uint8_t pdcap2_6) override;

    void setConfiguration(ByteVector DAMMAC, ByteVector ISODFNameOrVCIID) override;

    std::shared_ptr<Chip> getChip() const override
    {
        return DESFireEV1ISO7816Commands::getChip();
    }

    std::shared_ptr<ReaderCardAdapter> getReaderCardAdapter() const override
    {
        return DESFireEV1ISO7816Commands::getReaderCardAdapter();
    }

    void proximityCheck(std::shared_ptr<DESFireKey> key, uint8_t chunk_size) override;

    /**
     * \brief Selects an application. The card starts a new transaction: host transaction state is reset
     * (tracking disabled, configuration forgotten), even when the selection fails.
     */
    void selectApplication(unsigned int aid) override;
    void selectApplication(unsigned int aid1, unsigned int aid2) override;

    /**
     * \brief Deletes an application. The card aborts the ongoing transaction : host transaction state is reset.
     */
    void deleteApplication(unsigned int aid) override;

    /**
     * \brief Formats the card. The card aborts the ongoing transaction : host transaction state is reset.
     */
    void erase() override;

    /**
     * \brief Deletes a file. Deleting the tracked Transaction MAC file disables transaction proofing:
     * host transaction state is then reset.
     */
    void deleteFile(unsigned char fileno) override;

    /**
     * \brief Commits the ongoing transaction.
     *
     * When the host configuration requires CommitReaderID (see setTransactionReaderIDRequired) and it has not
     * been executed in this transaction, the commit is refused before anything is sent to the card.
     *
     * A 0x0C answer (no change to commit) is not an error : the result has noChanges set and no credential.
     */
    CommitTransactionResult commitTransaction(bool return_tmac) override;

    TransactionMACFileData readTransactionMacFile(unsigned char fileno) override;

    ByteVector commitReaderID(ByteVector readerid) override;

    void restoreTransfer(unsigned char target_fileno, unsigned char source_fileno) override;

    ByteVector readSignature(unsigned char address = 0x00) override;

    bool performECCOriginalityCheck() override;

    // Explicitly rejects NoCredential and Signature results. It doesn't interpret the signature structure or TMV
    [[nodiscard]] std::uint32_t decodeTransactionMACCounter(const CommitTransactionResult &result) override;

    [[nodiscard]] std::uint32_t decodeTransactionCounter(const TransactionManagement::TransactionCounter &tmc) override;

    /**
     * \brief Configures host side Transaction MAC verification.
     *
     * Validates and stores the application Transaction MAC key, card UID and Transaction MAC file number.
     * Initializes transaction MAC input tracking and resets the previously committed TMI so that subsequent
     * transactions can be verified using the configured parameters.
     *
     * \param applicationTMACKey Application Transaction MAC key used for session key
     *                           derivation and Transaction MAC verification.
     * \param uid Card UID used during Transaction MAC session-key derivation.
     * \param transactionMACFileNo File number of the application's Transaction MAC file.
     */
    void configureTransactionMAC(const ByteVector &applicationTMACKey, const ByteVector &uid,
                                 unsigned char transactionMACFileNo) override;

    void resetTransactionMACInput() override;

    ByteVector getTransactionMACInput() const override;

    /**
     * \brief Declares whether the application's Transaction MAC file requires CommitReaderID
     * (its access rights reference the CommitReaderID key).
     *
     * The library cannot discover this by itself without extra card commands. When required, commitTransaction()
     * refuses to send a commit without a prior CommitReaderID in the same transaction.
     * Must be called after configureTransactionMAC / configureTransactionSignature, which reset it to false.
     *
     * \throws LibLogicalAccessException If transaction tracking has not been configured.
     */
    void setTransactionReaderIDRequired(bool required);

    bool isTransactionReaderIDRequired() const noexcept;

    /**
     * \brief Whether host side TMI tracking is enabled (by Transaction MAC or Transaction Signature configuration).
     */
    bool isTransactionInputTrackingActive() const noexcept;

    [[nodiscard]] bool verifyTransactionMAC(const TransactionMACFileData &committed) const override;

    /**
     * \brief Sends GetCardUID and parses its response according to the specified card-generation policy.
     *
     * The command is always transmitted using CommMode.Full.
     */
    ByteVector getCardUIDWithPolicy(GetCardUIDPolicy policy);

    /**
     * \brief Retrieves the complete card UID.
     *
     * \return UID bytes (4, 7 or 10 bytes)
     */
    ByteVector getCardUID() override;

    void abortTransaction() override;

    ByteVector readData(unsigned char fileno, unsigned int offset, unsigned int length, EncryptionMode mode) override;

    void writeData(unsigned char fileno, unsigned int offset, const ByteVector &data, EncryptionMode mode) override;

    int32_t getValue(unsigned char fileno, EncryptionMode mode) override;

    /**
     * \brief Credit a value file.
     *
     * \param value Value from 0x00000000 to 0x7FFFFFFF.
     * \throws LibLogicalAccessException If the value is out of range, before anything is sent : the card would
     *         reject it (0x9E), aborting the ongoing transaction and ending the authentication.
     */
    void credit(unsigned char fileno, unsigned int value, EncryptionMode mode) override;

    /**
     * \brief Debit a value file.
     *
     * \param value Value from 0x00000000 to 0x7FFFFFFF.
     * \throws LibLogicalAccessException If the value is out of range, before anything is sent : the card would
     *         reject it (0x9E), aborting the ongoing transaction and ending the authentication.
     */
    void debit(unsigned char fileno, unsigned int value, EncryptionMode mode) override;

    /**
     * \brief Limited credit a value file.
     *
     * \param value Value from 0x00000000 to 0x7FFFFFFF. The parameter is signed (DESFire EV1 signature) but
     *        negative values are refused.
     * \throws LibLogicalAccessException If the value is out of range, before anything is sent : the card would
     *         reject it (0x9E), aborting the ongoing transaction and ending the authentication.
     */
    void limitedCredit(unsigned char fileno, int32_t value, EncryptionMode mode) override;

    ByteVector readRecords(unsigned char fileno, unsigned int offset, unsigned int length, EncryptionMode mode) override;

    void writeRecord(unsigned char fileno, unsigned int offset, const ByteVector &data, EncryptionMode mode) override;

    void clearRecordFile(unsigned char fileno) override;

  protected:
    /**
     * \brief Transmit a command.
     * \param cmd The command code.
     * \param buf The command buffer.
     * \param lc The command buffer length.
     * \param forceLc Undocumented.
     * \return The response.
     */
    ISO7816Response transmit(unsigned char cmd, const ByteVector &buf = ByteVector(),
                        unsigned char lc = 0, bool forceLc = false) override;

    /**
     * \brief Transmit a command.
     * \param cmd The command code.
     * \param buf The command buffer.
     * \param lc The command buffer length.
     * \param forceLc Undocumented.
     * \return The response.
     */
    ISO7816Response transmit_nomacv(unsigned char cmd,
                                    const ByteVector &buf = ByteVector(),
                                    unsigned char lc = 0, bool forceLc = false) override;

    virtual void validateTransactionMACConfiguration(const ByteVector &applicationTMACKey, const ByteVector &uid) const;

    /**
     * \brief A card command failed : the card aborts its transaction and ends the authentication, so the host
     * TMI is discarded and the host session is invalidated (authenticate again before protected commands).
     *
     * When the outcome is unknown (transport failure), discarding is also the safe choice : verification can then
     * only fail, never accept a transaction the host did not fully observe.
     */
    void onCardCommandFailed() noexcept override;

    /**
     * \brief Runs a card operation.
     * If it throws, the host TMI is discarded (see onCardCommandFailed) and the exception is rethrown.
     */
    template <typename Operation>
    auto runTransactionCommand(const Operation &operation) -> decltype(operation())
    {
        try
        {
            return operation();
        }
        catch (...)
        {
            onTransactionAborted();
            throw;
        }
    }

    /**
     * \brief Shared CommitTransaction implementation.
     *
     * \param signatureAllowed True when the card can answer TMC || TSV (DUOX Transaction Signature).
     */
    CommitTransactionResult commitTransactionAndTrack(bool return_tmac, bool signatureAllowed);

    /**
     * \brief Files whose bit is set (byte FileNo / 8, bit FileNo % 8, LSB first) are excluded from the TMI.
     *
     * \throws LibLogicalAccessException If transaction tracking has not been configured.
     */
    void setTransactionInputExclusionFileMap(std::uint32_t exclusionFileMap);

    /**
     * \brief Initializes host side Transaction MAC Input (TMI) tracking.
     *
     * Clears the current TMI and invalidates any previously committed transaction input.
     * Enables tracking of transaction-related commands so that the accumulated TMI can be
     * retained when a transaction is successfully committed.
     *
     * This method initializes transaction input tracking independently of the cryptographic mechanism
     * used to authenticate the transaction and therefore does not configure or derive any transaction MAC keys.
     */
    void initializeTransactionMACInputTracking(unsigned char fileNo);
    
    /**
     * \brief Resets application specific Transaction Management state.
     *
     * Discards pending TMI tracking and invalidates application specific Transaction MAC verification configuration.
     *
     * Must be called whenever the selected application changes.
     */
    void resetApplicationTransactionState() noexcept;

    /**
     * \brief Forgets the Transaction MAC key and UID (the key is wiped from memory). TMI tracking is unaffected.
     *
     * Transaction MAC and Transaction Signature are exclusive in an application (a single TransactionMAC file):
     * enabling Transaction Signature must not leave a Transaction MAC configuration of a previous application usable.
     */
    void clearTransactionMACConfiguration() noexcept;

    /**
     * \brief Keeps the TMI of the transaction the card just committed, for later TMV / TSV verification.
     */
    void onTransactionCommitted() noexcept;

    /**
     * \brief Discards the TMI of the transaction the card just aborted (explicitly or implicitly).
     * The TMI of the last committed transaction is kept for verification.
     */
    void onTransactionAborted() noexcept;

    /**
     * \brief Whether a non-empty TMI of a successfully committed transaction is available for verification.
     */
    bool hasCommittedTransactionMACInput() const noexcept;

    /**
     * \brief Whether an operation on this file belongs to the TMI.
     *
     * True once TMI tracking has been initialized (Transaction MAC or Transaction Signature),
     * except for the Transaction MAC file itself and files of the TMI exclusion file map.
     */
    bool shouldTrackTransactionInput(unsigned char fileno) const noexcept;

    /**
     * \brief Appends the TMI update of a successful operation, when tracking is active.
     *
     * \param appendUpdate Called with an empty DESFireTransactionMACInput to fill with the operation update.
     */
    template <typename AppendUpdate>
    void appendTransactionInput(const AppendUpdate &appendUpdate)
    {
        DESFireTransactionMACInput update;
        appendUpdate(update);
        ByteVector input = update.data();
        if (!input.empty())
            input[0] = getCardInstruction(input[0]);
        transactionMACInput_.appendUpdate(input);
    }

    /**
     * \brief Appends the TMI update of a successful operation on a file, when that file is tracked.
     */
    template <typename AppendUpdate>
    void trackTransactionInput(unsigned char fileno, const AppendUpdate &appendUpdate)
    {
        if (shouldTrackTransactionInput(fileno))
            appendTransactionInput(appendUpdate);
    }

    // Shared Transaction Management configuration and lifecycle.
    // Active once TMI tracking has been initialized, by Transaction MAC or Transaction Signature configuration.
    unsigned char transactionManagementFileNo_ = 0xFF;
    TransactionMACState transactionMACState_   = TransactionMACState::Disabled;

    // Transaction MAC Input (TMI) shared by Transaction MAC and Transaction Signature
    DESFireTransactionMACInput transactionMACInput_;
    ByteVector lastCommittedTransactionMACInput_;

    // Mechanism specific TMAC/Transaction MAC Value (TMAC/TMV) configuration
    ByteVector transactionMACKey_;
    ByteVector transactionMACUID_;
    bool transactionMACConfigured_ = false;

    // Files excluded from the TMI (DUOX TMI exclusion file map, as configured in the Transaction MAC file)
    std::uint32_t transactionInputExclusionFileMap_ = 0;

    // ReaderID
    bool readerIDCommitted_ = false; // CommitReaderID succeeded in the ongoing transaction
    bool readerIDRequired_  = false; // Host configuration : the Transaction MAC file requires CommitReaderID

  protected:
    /**
     * \brief Generic method to create read file cmd.
     * \param cmd The command to send
     * \param mode The communication mode
     * \return The data buffer.
     */
    ISO7816Response handleReadCmd(unsigned char cmd, const ByteVector &data,
                             EncryptionMode mode) override;

    /**
     * \brief Generic method to read data from a file.
     * \param err The last error code
     * \param firstMsg The first message to send
     * \param length The length to read
     * \param mode The communication mode
     * \return The data buffer.
     */
    ByteVector handleReadData(unsigned char err, const ByteVector &firstMsg,
                              unsigned int length, EncryptionMode mode) override;

    /**
     * \brief The most bytes that a write command sends in one frame.
     */
    virtual size_t getWriteFrameLength() const;

    /**
     * \brief The instruction code that the card uses for a data command of DESFire EV2, as the
     * Transaction MAC includes it. The newer cards have other codes for some of them.
     */
    virtual unsigned char getCardInstruction(unsigned char cmd) const;

    /**
     * \brief Generic method to write data into a file.
     * \param cmd The command to send
     * \param parameters The command parameters
     * \param data The data buffer
     * \param mode The communication mode
     */
    void handleWriteData(unsigned char cmd, const ByteVector &parameters,
                         const ByteVector &data, EncryptionMode mode) override;

  private:
    static ByteVector createDelegatedApplicationParam(
        unsigned int aid, unsigned short DAMSlotNo, unsigned char DAMSlotVersion,
        unsigned short quotatLimit, DESFireKeySettings settings, unsigned char maxNbKeys,
        DESFireKeyType cryptoMethod, FidSupport fidSupported, unsigned short isoFID,
        ByteVector isoDFName, unsigned char numberKeySets, unsigned char maxKeySize,
        unsigned char actualkeySetVersion, unsigned char rollkeyno,
        bool specificCapabilityData, bool specificVCKeys);

    /**
     * \brief Record size of a linear or cyclic record file, read from its file settings.
     *
     * \throws LibLogicalAccessException If the file is not a record file or its record size is zero.
     */
    std::uint32_t getRecordFileRecordSize(unsigned char fileno, const char *operation);

};

} // namespace logicalaccess
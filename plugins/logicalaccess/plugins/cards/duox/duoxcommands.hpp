#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <logicalaccess/plugins/cards/duox/duoxevcharging.hpp>
#include <logicalaccess/plugins/cards/duox/duoxconfiguration.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3commands.hpp>
#include <logicalaccess/plugins/cards/desfire/lla_cards_desfire_api.hpp>

#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>

namespace logicalaccess
{

// TODO Move it somewhere else later, required for current .hpp
enum class DUOXChangeKeyCommand
{
    ChangeKey,
    ChangeKeyEV2
};

/**
 * \brief Options for the DUOX ManageKeyPair command
 *
 * ManageKeyPair (0x46) supports :
 *  - Generating a new key pair
 *  - Importing a private key
 *  - Updating the metadata of an existing key pair
 */
enum class DUOXManageKeyPairOption : std::uint8_t
{
    GenerateKeyPair  = 0x00,
    ImportPrivateKey = 0x01,
    UpdateMetadata   = 0x02
};

/**
 * \brief The settings of an ECC private key, see DUOXCommands::manageKeyPair().
 */
struct DUOXECCPrivateKeyMetadata
{
    std::uint8_t keyNo;
    CurveID curveId;
    std::uint16_t keyPolicy;
    std::uint8_t writeAccess;
    std::uint32_t keyUsageCtrLimit;
    std::uint32_t keyUsageCtr;

    DUOXECCPrivateKeyMetadata()
        : keyNo(0)
        , curveId(CurveID::NIST_P256)
        , keyPolicy(0)
        , writeAccess(0)
        , keyUsageCtrLimit(0)
        , keyUsageCtr(0)
    {
    }
};

/**
 * \brief The settings of a CA root public key, see DUOXCommands::manageCARootKey().
 */
struct DUOXCARootKeyMetadata
{
    std::uint8_t keyNo;
    CurveID curveId;
    std::uint16_t accessRights;
    std::uint8_t writeAccess;
    std::uint8_t readAccess;
    std::uint8_t crlFile;
    std::uint32_t crlFileAid;

    DUOXCARootKeyMetadata()
        : keyNo(0)
        , curveId(CurveID::NIST_P256)
        , accessRights(0)
        , writeAccess(0)
        , readAccess(0)
        , crlFile(0)
        , crlFileAid(0)
    {
    }
};

/**
 * \brief What DUOXCommands::getKeySettings() returns.
 */
enum class DUOXKeySettingsOption : std::uint8_t
{
    KeySettings,
    ECCPrivateKeyMetadata,
    CARootKeyMetadata
};

/**
 * \brief The answer of DUOXCommands::getKeySettings().
 * responseType tells which fields are set: eccPrivateKeys, caRootKeys, or all the other ones.
 */
struct DUOXKeySettings
{
    DUOXKeySettingsOption responseType;

    bool piccLevel;

    std::uint8_t keySettings;

    std::uint8_t maxNoOfKeys;
    std::uint8_t keyType;
    std::uint8_t numberOfKeys;

    bool hasApplicationKeySetSettings;
    std::uint8_t aksVersion;
    std::uint8_t noKeySets;
    std::uint8_t maxKeySize;
    std::uint8_t appKeySetSettings;

    std::vector<DUOXECCPrivateKeyMetadata> eccPrivateKeys;
    std::vector<DUOXCARootKeyMetadata> caRootKeys;

    DUOXKeySettings()
        : responseType(DUOXKeySettingsOption::KeySettings)
        , piccLevel(false)
        , keySettings(0)
        , maxNoOfKeys(0)
        , keyType(0)
        , numberOfKeys(0)
        , hasApplicationKeySetSettings(false)
        , aksVersion(0)
        , noKeySets(0)
        , maxKeySize(0)
        , appKeySetSettings(0)
    {
    }
};

/**
 * \brief The variants of the ECC authentication, as sent to the card.
 */
enum class AuthMethod : std::uint8_t
{
    AsymmetricMutualWithCertificate    = 0x80,
    AsymmetricMutualWithoutCertificate = 0xA0,
    ReaderUnilateralWithCertificate    = 0x40,
    ReaderUnilateralWithoutCertificate = 0x60
};

/**
 * \brief Selects the operation supported by a DUOX Transaction MAC file.
 */
enum class DUOXTransactionMACFileMode
{
    TransactionMAC, // Enables Transaction MAC generation and verification
    TransactionSignature // Enables Transaction Signature using an application ECC private key
};

/**
 * \brief Describes the parameters required to create a DUOX Transaction MAC or Transaction Signature file.
 *
 * The selected mode and access rights determine whether the Transaction MAC key parameters are required.
 * The Transaction Signature mode additionally requires an ECC private key number.
 *
 * DUOX-specific options control the exclusion of files from Transaction MAC or Transaction Signature input calculation.
 */
struct DUOXTransactionMACFileOptions
{
    unsigned char fileNo             = 0;          // File number in the targeted application
    EncryptionMode communicationMode = CM_ENCRYPT; // Communication mode used for the file
    DESFireAccessRights accessRights{};            // Access conditions for reading, writing and changing the file

    DUOXTransactionMACFileMode mode = DUOXTransactionMACFileMode::TransactionMAC;

    // Transaction MAC key
    // Required for Transaction MAC mode and Transaction Signature configurations with authenticated CommitReaderID
    std::shared_ptr<DESFireKey> transactionMACKey;

    // Transaction Signature only : ECC private key number
    unsigned char transactionSignatureKeyNo = 0;

    // Enables DUOX exclusion of selected files from TMAC/TSIG calculation : FileOption bit 6
    bool excludeFilesFromTMI = false;

    // Bitmask identifying files excluded from TMAC/TSIG calculation
    // Present in the command header only when exclusion is enabled
    std::uint32_t tmiExclusionFileMap = 0;
};

/**
 * \brief Optional ECC key number.
 *
 * Used to distinguish between an absent key number and key number 0.
 * 
 * \remarks This struct will be removed when std::optional becomes available.
 */
struct KeyNo
{
    std::uint8_t value;
    bool hasValue;

    KeyNo()
        : value(0)
        , hasValue(false)
    {
    }

    explicit KeyNo(std::uint8_t v)
        : value(v)
        , hasValue(true)
    {
    }
};

/**
 * \brief Supported CryptoRequest actions
 */
enum class CryptoAction : std::uint8_t
{
    ECCSign = 0x03,
    Echo    = 0xFD
};

/**
 * \brief Supported ECC signature operations
 */
enum class ECCSignOperation : std::uint8_t
{
    Initialize             = 0x01,
    Update                 = 0x02,
    Finalize               = 0x03,
    OneShot                = 0x04,
    OneShotPrecomputedHash = 0x05
};

/**
 * \brief Supported ECC signature algorithms
 */
enum class ECCSignAlgorithm : std::uint8_t
{
    ECDSA_SHA256 = 0x00
};

/**
 * \brief Base commands class for DUOX cards
 *
 * DUOX is based on the DESFire EV3 command architecture. This class provides
 * the DUOX-specific command abstraction while reusing the DESFire EV3 command interface and behavior
 * 
 * Concrete DUOX command implementations, such as DUOXISO7816Commands, derive
 * from this class together with the appropriate transport-specific command implementation
 * 
 * This class is intended to serve as the common DUOX command abstraction
 */
class LLA_CARDS_DESFIRE_API DUOXCommands : public DESFireEV3Commands
{
  public:
    ~DUOXCommands() override;

    /**
     * \brief Manage an asymmetric private key entry
     *
     * This implements the DUOX ManageKeyPair command
     *
     * Depending on option :
     *
     *  - GenerateKeyPair :
     *      Generates a key pair on the card. The generated public key is returned by the card
     *
     *  - ImportPrivateKey :
     *      Imports privateKey into the selected key slot
     *
     *  - UpdateMetadata :
     *      Updates the metadata of an existing key pair. The private key itself is not modified
     *
     * \param keyNo Key number to manage
     * \param option Operation to perform
     * \param curveId Curve used by the key pair
     * \param keyPolicy Two byte DUOX key policy
     * \param writeAccess Write access condition
     * \param kucLimit Four byte Key Usage Counter limit
     * \param privateKey Private key to import. It is only used with ImportPrivateKey
     *
     * \return The generated public key for GenerateKeyPair. For the other operations, the response is empty
     */
    virtual ByteVector manageKeyPair(std::uint8_t keyNo, DUOXManageKeyPairOption option,
                                     CurveID curveId, std::uint16_t keyPolicy,
                                     std::uint8_t writeAccess, std::uint32_t kucLimit,
                                     const ByteVector &privateKey = ByteVector(),
                                     EncryptionMode commMode = CM_ENCRYPT) = 0;

    /**
     * \brief Creates or updates a CA root public key entry.
     *
     * Configures the public key, curve, access rights, read/write access conditions,
     * and optional certificate revocation settings and trusted issuer name.
     *
     * \param keyNo Key number of the CA root public key entry to create or update.
     * \param curveId Elliptic curve associated with the public key.
     * \param accessRights Access rights bitmap associated with the CA root public key entry.
     * \param writeAccess Access condition and communication mode for updating the entry.
     * \param readAccess Access condition and communication mode for exporting the public key.
     * \param crlFile Certificate Revocation List (CRL) file number and revocation configuration.
     * \param crlFileAid Application identifier (AID) of the application containing the CRL file.
     * \param publicKey Uncompressed public key (65 bytes : 0x04 || X || Y).
     * \param issuer (Optional) Trusted issuer name; empty disables issuer checking.
     * \param commMode Requested communication mode; defaults to full communication.
     */
    virtual void manageCARootKey(std::uint8_t keyNo, CurveID curveId,
                                 std::uint16_t accessRights, std::uint8_t writeAccess,
                                 std::uint8_t readAccess, std::uint8_t crlFile,
                                 std::uint32_t crlFileAid, const ByteVector &publicKey,
                                 const ByteVector &issuer,
                                 EncryptionMode commMode = CM_ENCRYPT) = 0;

    /**
     * \brief Exports a CA root public key.
     *
     * Exports the public key in uncompressed point representation (0x04 || X || Y).
     * Authentication and communication mode are determined by the targeted key's ReadAccess configuration.
     *
     * \param keyNo CA root key number to export.
     * \param commMode Requested communication mode; defaults to full communication.
     *
     * \return The exported public key as a byte vector.
     */
    virtual ByteVector exportKey(std::uint8_t keyNo, EncryptionMode commMode = CM_ENCRYPT) = 0;

    /**
     * \brief Authenticate with another key, in the transaction started by authenticateEV2First().
     * \param keyno The key number.
     * \param currentKey The AES key, or null for the one that is known for this number.
     */
    virtual void authenticateEV2NonFirst(uint8_t keyno, std::shared_ptr<DESFireKey> currentKey = nullptr) = 0;

    /**
     * \brief Returns the amount of free memory available on the DUOX card
     *
     * The FreeMem command uses MAC communication mode and returns a three byte
     * little-endian MemSize value
     *
     * This implementation intentionally does not delegate to the legacy
     * DESFireEV1ISO7816Commands::getFreeMem() which silently returns 0 for an
     * invalid response length. DUOX treats such a response as a protocol error
     *
     * \return The available free memory in bytes
     * \throws LibLogicalAccessException if the response does not contain exactly three bytes
     */
    virtual std::uint32_t freeMem() = 0;

    /**
     * \brief Get the key settings of the selected application, or of the card.
     * \param option The information to get.
     */
    virtual DUOXKeySettings getKeySettings(DUOXKeySettingsOption option = DUOXKeySettingsOption::KeySettings) = 0;

    /**
     * \brief Change a key of the active key set.
     * \param keyNo The key number.
     * \param newKey The new key.
     */
    virtual void changeKey(std::uint8_t keyNo, std::shared_ptr<DESFireKey> newKey) = 0;

    // TODO Rewrite function later
    //virtual void changeKeyEV2(std::uint8_t keySetNo, std::uint8_t keyNo, std::shared_ptr<DESFireKey> newKey) = 0;

    /**
     * \brief Create the file where the card writes a MAC or a signature of each transaction.
     */
    virtual void createTransactionMACFile(const DUOXTransactionMACFileOptions &options) = 0;
    
    /**
     * \brief Get the transaction counter as a number.
     * \throw LibLogicalAccessException if the result contains no signature.
     */
    [[nodiscard]] virtual std::uint32_t decodeTransactionSignatureCounter(const CommitTransactionResult &result) = 0;
    /**
     * \brief Get the transaction counter as a number, with a MAC or a signature.
     * \throw LibLogicalAccessException if the result contains none of them.
     */
    [[nodiscard]] virtual std::uint32_t decodeTransactionResultCounter(const CommitTransactionResult &result) = 0;

    /**
     * \brief Check the signature of the last transaction that was committed.
     * \param committed The value returned by commitTransaction().
     * \param applicationPublicKey The public key of the application.
     * \return Whether the signature matches what was recorded.
     * \throw LibLogicalAccessException if no transaction was recorded, see configureTransactionSignature().
     */
    [[nodiscard]] virtual bool verifyTransactionSignature(const TransactionSignatureFileData &committed,
                               EVP_PKEY *applicationPublicKey) const = 0;

    /**
     * \brief Record what is read and written from now on, to check the signature of the card with
     * verifyTransactionSignature().
     * \param transactionManagementFileNo The file created by createTransactionMACFile().
     */
    virtual void configureTransactionSignature(unsigned char transactionManagementFileNo) = 0;

    /**
     * \brief Authenticate the reader with an ECC key, and the card too if this is mutual.
     * \param caRootKeyNo The CA root key of the card that checks the certificate, 0 to 7.
     * \param secondaryCaRootKeyNo The second CA root key, 0 to 7.
     * \param curve The curve of the keys.
     * \param mutualAuthentication Whether the card also authenticates.
     * \param certificatePresent Whether the certificate of the reader is sent.
     * \param certFileNo The file of the card with its certificate.
     * \param privateKeyNo The private key of the card, 0 to 7, if this is mutual.
     * \param privateKey The private key of the reader. It has to be empty if this is not mutual.
     * \param certificate The certificate of the reader in DER, 880 bytes at most. Empty if
     * certificatePresent is false.
     * \warning This only works if mutualAuthentication is true. Otherwise, call the two steps instead.
     */
    virtual void isoGeneralAuthenticate(std::uint8_t caRootKeyNo,
                                        std::uint8_t secondaryCaRootKeyNo,
                                        CurveID curve, bool mutualAuthentication,
                                        bool certificatePresent, std::uint8_t certFileNo,
                                        std::uint8_t privateKeyNo,
                                        const ByteVector &privateKey,
                                        const ByteVector &certificate) = 0;

    
    /**
     * \brief The first step of isoGeneralAuthenticate(): exchange the ephemeral keys.
     */
    virtual void isoGeneralAuthenticatePart1(std::uint8_t caRootKeyNo,
                                     std::uint8_t secondaryCaRootKeyNo, CurveID curve,
                                     bool mutualAuthentication, bool certificatePresent,
                                     std::uint8_t certFileNo,
                                     std::uint8_t privateKeyNo) = 0;

    /**
     * \brief The second step of isoGeneralAuthenticate(): send the signature of the reader. No other
     * command can be sent to the card between the two steps.
     * \param privateKey The private key of the reader. It is always required.
     * \param certificate The certificate of the reader in DER, if it was announced in the first step.
     */
    virtual void isoGeneralAuthenticatePart2(const ByteVector &privateKey,
                                     const ByteVector &certificate) = 0;

    /**
     * \brief Authenticate the card with one of its ECC keys.
     * \param keyno The private key of the card, 0 to 7.
     * \param rndA A random challenge, 16 bytes.
     * \param optsA The options, 233 bytes at most.
     */
    virtual ByteVector isoInternalAuthenticate(unsigned char keyno, const ByteVector &rndA,
                                    const ByteVector &optsA = ByteVector()) = 0;

    /**
     * \brief Execute the DUOX ISO/IEC 7816-4 SELECT FILE command
     *
     * This is the DUOX-specific implementation of ISO/IEC 7816-4 INS A4
     *
     * Unlike the generic LLA ISO7816Commands::selectFile() this method :
     * - Always emits the Le field
     * - Supports both short and extended Le encoding
     * - Supports the DUOX-specific FCI response formats
     *
     * \param p1 Selection method
     * \param p2 FCI option :
     *  0x00 = request FCI,
     *  0x0C = do not return FCI
     * \param data ISO7816 selection reference
     * \param le Maximum expected response length
     *
     * \return Complete ISO7816 data response
     *
     * \throws LibLogicalAccessException if the parameters are invalid, the transport fails
     * or the card returns an invalid response
     */
    virtual ByteVector isoSelectFile(std::uint8_t p1, std::uint8_t p2, const ByteVector &data, std::uint32_t le) = 0;

    /**
     * \brief Execute DUOX ISOSelectFile using the maximum short APDU response length
     *
     * Le = 0x00 (response up to 256 bytes)
     */
    virtual ByteVector isoSelectFile(std::uint8_t p1, std::uint8_t p2, const ByteVector &data) = 0;

    /**
     * \brief Select a DUOX application by ISO DF name.
     * 
     * This is a convenience overload for ISOSelectFile using selection method P1 = 0x04
     * 
     * For EV Charging, the application is selected using its DF name "A0000008450000000000000000000001"
     *
     * \param dfName ISO/IEC 7816-4 DF name
     * \param returnFCI true to request FCI, false otherwise
     */
    virtual ByteVector isoSelectFile(const ByteVector &dfName, bool returnFCI = true) = 0;

    /**
     * \brief Select a DUOX application and request its ECC authentication FCI
     *
     * Selects the application by its DF name and requests the FCI containing the PICC ephemeral public key
     * used for integrated ECC-based authentication.
     *
     * The minimum expected response length is 69 bytes.
     * Le = 0 is accepted because the short APDU encoding 0x00 requests up to 256 response bytes
     *
     * \param dfName ISO/IEC 7816-4 DF name of the targeted application
     * \param le Maximum expected response length. Must be 0 or at least 69 and no greater than 65536
     *
     * \return The data portion of the ISO7816 response containing the DUOX ECC authentication FCI
     */
    virtual ByteVector isoSelectApplicationWithECCFCI(const ByteVector &dfName, std::uint32_t le) = 0;

    /**
     * \brief Select a DUOX application and request fast UID retrieval
     *
     * Selects the application by its DF name and requests the FCI containing the encrypted UID used for fast UID retrieval.
     *
     * The minimum expected response length is 36 bytes.
     * Le = 0 is also accepted because the short APDU encoding 0x00 requests up to 256 response bytes
     *
     * \param dfName ISO/IEC 7816-4 DF name of the targeted application
     * \param le Maximum expected response length. Must be 0 or at least 36 and no greater than 65536
     *
     * \return The data portion of the ISO7816 response containing the DUOX encrypted-UID FCI
     */
    virtual ByteVector isoSelectApplicationForFastUID(const ByteVector &dfName, std::uint32_t le) = 0;

    /**
     * \brief Execute the DUOX ISOGeneralAuthenticateFinal command
     *
     * Completes an ECC-based mutual or reader-unilateral authentication previously initiated by ISOSelectFile
     *
     * The caller is responsible for preparing Msg.A.enc, including the encrypted authentication payload
     * and Cert.A when required.
     *
     * \param caRootKeyNo Targeted CA Root Key number
     * \param authMethod Authentication method
     * \param certA Certificate A used to construct Msg.A.enc, when required by authentication method
     * \param certFileNo Certificate file number encoded in OptsA
     * \param privateKeyNo ECC private key number encoded in OptsA
     * \param ePublicA PCD ephemeral public key in uncompressed point format
     * \param msgAEnc Encrypted Msg.A.enc authentication data object
     * \param curve ECC curve associated with the authentication operation
     * \param le Maximum expected response length
     *
     * \return Decrypted-response input
     */
    virtual ByteVector isoGeneralAuthenticateFinal(std::uint8_t caRootKeyNo, AuthMethod authMethod,
        const ByteVector &certA, std::uint8_t certFileNo, std::uint8_t privateKeyNo, const ByteVector &ePublicA,
        const ByteVector &msgAEnc, CurveID curve, std::uint32_t le) = 0;

    /**
     * \brief Abort pending transactional changes.
     *
     * This operation must not be interpreted as proof that a preceding
     * commit with an uncertain transport outcome was rolled back.
     *
     * \throws LibLogicalAccessException on card or transport failure.
     */
    virtual void abortTransaction() = 0;

    /**
     * \brief Executes a generic CryptoRequest command.
     *
     * \param action Crypto API action to execute.
     * \param commandData Action-specific command data.
     * \param commMode Communication mode configured for CryptoRequest.
     *
     * \return Card response data.
     *
     * \throws LibLogicalAccessException on invalid parameters, transport errors or unsuccessful card execution
     */
    virtual ByteVector cryptoRequest(CryptoAction action, const ByteVector &commandData,
                                     EncryptionMode commMode = CM_ENCRYPT) = 0;

    /**
     * \brief Generates an ECC signature.
     *
     * Supports initialization, incremental data updates, finalization and one-shot signing of raw data
     * or a precomputed SHA-256 hash.
     *
     * Key number and algorithm parameters are required only for initialization and one-shot operations.
     *
     * \param operation ECC signing operation.
     * \param keyNo ECC private key number.
     * \param inputData Raw data or SHA-256 hash.
     * \param commMode CryptoRequest communication mode.
     *
     * \return Empty vector for Initialize/Update; 64 byte raw ECDSA signature for Finalize/OneShot
     */
    virtual ByteVector cryptoRequestECCSign(ECCSignOperation operation, const ByteVector &inputData,
                                            EncryptionMode commMode = CM_ENCRYPT, KeyNo keyNo = KeyNo()) = 0;

    /**
     * \brief Echoes additional data through the Crypto API.
     *
     * \param additionalData Additional bytes to echo.
     * \param commMode CryptoRequest communication mode.
     *
     * \return Echoed response data
     */
    virtual ByteVector cryptoRequestEcho(const ByteVector &additionalData, EncryptionMode commMode = CM_ENCRYPT) = 0;

    /**
     * \brief Reads data from an EV Charging StandardDataFile.
     *
     * Supported file numbers :
     * - 0x00: EV Charging certificate
     * - 0x01: Additional EV Charging data
     *
     * \param fileNo Target EV Charging file number.
     * \param lengthFormat APDU length encoding format.
     *
     * \return Complete file content.
     */
    virtual ByteVector VDE_ReadData(duox_ev_charging::FileNo fileNo,
                                    duox_ev_charging::APDULengthFormat lengthFormat =
                                        duox_ev_charging::APDULengthFormat::Short) = 0;

    /**
     * \brief Writes additional data to the EV Charging application.
     *
     * \param data Data to write.
     */
    virtual void VDE_WriteData(const ByteVector &data) = 0;

    /**
     * \brief Signs a 32 byte challenge using the card's BrainpoolP256r1 private key.
     * 
     * The card uses its provisioned BrainpoolP256r1 private key (KeyID.ECCPrivateKey, KeyNo 0x00).
     *
     * The signature is returned in raw 64 byte r || s format.
     *
     * \param challenge Exactly 32 bytes of challenge data.
     * 
     * \return 64 byte raw ECDSA signature (r || s)
     */
    virtual ByteVector VDE_ECDSASign(const ByteVector &challenge) = 0;

    /**
     * \brief Locks the EV Charging additional data file.
     *
     * This is the locking operation of VDE_WriteData, with P2 = 0x01.
     * No data field is transmitted.
     *
     * Once successfully locked, further writes are prevented.
     */
    virtual void VDE_LockData() = 0;

    /**
     * \brief Updates DUOX PICC or application configuration.
     *
     * The communication mode is always CM_ENCRYPT.
     *
     * The configuration level is determined from the currently selected application.
     *
     * \param configuration Serialized configuration option and data
     */
    virtual void setConfiguration(const duox::configuration::Payload &configuration, bool delegatedApplication = false) = 0;

};

} // namespace logicalaccess
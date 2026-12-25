#pragma once

#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>

namespace logicalaccess
{
#ifndef DFEV3_INS
#define DFEV3_INS

#define DFEV3_INS_GET_FILE_COUNTERS 0xF6

#endif
class DESFireEV3Chip;

/**
 * \brief The DESFire EV3 base commands class.
 *
 * We do not reimplement or add anything yet.
 */
class LLA_CARDS_DESFIRE_API DESFireEV3Commands : public DESFireEV2Commands
{
  public:
    // We inherit everything from EV2.
    // We are backward compat mode only.
    ~DESFireEV3Commands() override;

    /**
     * \brief Get file related counters used for SDM.
     * \param fileno The file number.
     * \return The file counters.
     */
    virtual ByteVector getFileCounters(unsigned char fileno) = 0;

    /**
     * \brief Create a standard data file.
     * \param fileno,comSettings,accessRights,fileSize,isoFID,multiAccessRights
     * See DESFireEV2Commands::createStdDataFile().
     * \param sdmAndMirroring Whether Secure Dynamic Messaging can be enabled later, with
     * changeFileSettings().
     */
    virtual void createStdDataFile(unsigned char fileno, EncryptionMode comSettings,
                                   const DESFireAccessRights &accessRights,
                                   unsigned int fileSize,
                                   unsigned short isoFID,
                                   bool multiAccessRights,
                                   bool sdmAndMirroring) = 0;

    /**
     * \brief Change the settings of a file, with the ones of Secure Dynamic Messaging (SDM): the card
     * then inserts its UID, a counter and a MAC in what is read without authentication.
     * \param fileno The file number.
     * \param comSettings The communication mode.
     * \param accessRights The access rights, 1 to 8.
     * \param sdmAndMirroring Whether SDM is enabled. The parameters that start with sdm, and the
     * offsets, only matter in this case.
     * \param tmcLimit The maximum value of the transaction counter, 0 for none.
     * \param sdmVCUID Whether the UID is inserted.
     * \param sdmReadCtr Whether the read counter is inserted.
     * \param sdmReadCtrLimit Whether the number of reads is limited to sdmReadCtrLimitValue.
     * \param sdmEncFileData Whether a part of the file is encrypted.
     * \param asciiEncoding Whether what is inserted is in hexadecimal characters.
     * \param sdmAccessRights The keys of SDM: readAccess for the UID and the counter, writeAccess for the
     * file data and the MAC, changeAccess to read the counter with getFileCounters().
     * \param vcuidOffset Where the UID is inserted, in clear.
     * \param sdmReadCtrOffset Where the counter is inserted, in clear.
     * \param piccDataOffset Where the encrypted UID and counter are inserted.
     * \param sdmMacInputOffset The start of the data used to compute the MAC.
     * \param sdmEncOffset The start of the encrypted data.
     * \param sdmEncLength The length of the encrypted data.
     * \param sdmMacOffset Where the MAC is inserted.
     * \param sdmReadCtrLimitValue The maximum number of reads.
     * All the offsets are in bytes from the start of the file.
     */
    virtual void changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                                    std::vector<DESFireAccessRights> accessRights,
                                    bool sdmAndMirroring,
                                    unsigned int tmcLimit,
                                    bool sdmVCUID,
                                    bool sdmReadCtr,
                                    bool sdmReadCtrLimit,
                                    bool sdmEncFileData,
                                    bool asciiEncoding,
                                    DESFireAccessRights sdmAccessRights,
                                    unsigned int vcuidOffset,
                                    unsigned int sdmReadCtrOffset,
                                    unsigned int piccDataOffset,
                                    unsigned int sdmMacInputOffset,
                                    unsigned int sdmEncOffset,
                                    unsigned int sdmEncLength,
                                    unsigned int sdmMacOffset,
                                    unsigned int sdmReadCtrLimitValue) = 0;

    /**
     * \brief Check that this is an original card, with the originality key that is in a SAM AV3.
     * \return True. A card that is not original makes the authentication throw.
     * \throw LibLogicalAccessException if there is no SAM AV3.
     */
    virtual bool performAESOriginalityCheck() = 0;

  private:
    std::shared_ptr<DESFireEV3Chip> getDESFireEV3Chip() const;
};

}

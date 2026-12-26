/**
 * \file desfirelightcommands.hpp
 * \brief Commands of the MIFARE DESFire Light, in addition to the ones of the DESFire EV2.
 */

#ifndef LOGICALACCESS_DESFIRELIGHTCOMMANDS_HPP
#define LOGICALACCESS_DESFIRELIGHTCOMMANDS_HPP

#include <cstdint>
#include <vector>

#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>

namespace logicalaccess
{
/**
 * \brief The new number and ISO identifier of a file.
 */
struct LLA_CARDS_DESFIRE_API DESFireLightFileName
{
    unsigned char oldFileno;
    unsigned char newFileno;
    unsigned short isoFID; /**< The ISO file identifier, 0 to keep the current one. */
};

/**
 * \brief The one-time settings of the value file.
 */
struct LLA_CARDS_DESFIRE_API DESFireLightValueFile
{
    unsigned char fileno;
    std::int32_t lowerLimit;
    std::int32_t upperLimit;
    std::int32_t value;
    bool freeGetValue;         /**< Read the value without authentication. */
    bool limitedCreditEnabled; /**< Allow limitedCredit(). */
};

class LLA_CARDS_DESFIRE_API DESFireLightCommands : public ICommands
{
  public:
    /**
     * \brief Change a record, or a part of it.
     * \param fileno The file number.
     * \param recordNo The record, 0 for the last one written.
     * \param offset The offset in the record.
     * \param data The data to write.
     * \param mode The communication mode of the file.
     */
    virtual void updateRecord(unsigned char fileno, unsigned int recordNo, unsigned int offset,
                              const ByteVector &data, EncryptionMode mode) = 0;

    /**
     * \brief Delete the Transaction MAC file, the only one that can be created and deleted.
     *
     * The card is delivered with this file, and doesn't keep changes without
     * commitTransaction() as long as it exists.
     */
    virtual void deleteTransactionMACFile(unsigned char fileno) = 0;

    /**
     * \brief Change the ISO name and identifier of the application.
     * \warning The card only accepts this once.
     * \param dfName The name, from 1 to 16 bytes.
     * \param isoFID The ISO file identifier.
     */
    virtual void renameApplication(const ByteVector &dfName, unsigned short isoFID) = 0;

    /**
     * \brief Change the number and the ISO identifier of files.
     * \warning The card only accepts this once: give both files in one call.
     * \param files One or two files. Give an ISO identifier to all of them, or to none.
     */
    virtual void renameFiles(const std::vector<DESFireLightFileName> &files) = 0;

    /**
     * \brief Set the limits and the content of the value file.
     * \warning The card only accepts this once.
     */
    virtual void configureValueFile(const DESFireLightValueFile &settings) = 0;
};
}

#endif /* LOGICALACCESS_DESFIRELIGHTCOMMANDS_HPP */

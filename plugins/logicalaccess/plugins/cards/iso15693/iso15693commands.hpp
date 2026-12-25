/**
 * \file iso15693commands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ISO15693 commands.
 */

#ifndef LOGICALACCESS_ISO15693COMMANDS_HPP
#define LOGICALACCESS_ISO15693COMMANDS_HPP

#include <logicalaccess/key.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693location.hpp>
#include <logicalaccess/cards/commands.hpp>

namespace logicalaccess
{
#define CMD_ISO15693 "ISO15693"

/**
 * \brief The ISO15693 commands class.
 */
class LLA_CARDS_ISO15693_API ISO15693Commands : public Commands
{
  public:
    ISO15693Commands()
        : Commands(CMD_ISO15693)
    {
    }

    explicit ISO15693Commands(std::string ct)
        : Commands(ct)
    {
    }

    /**
     * \brief ISO15693 System information.
     */
    struct SystemInformation
    {
        bool hasDSFID;             /**< \brief The DSFID is supported */
        bool hasAFI;               /**< \brief The AFI is supported */
        bool hasVICCMemorySize;    /**< \brief The VICC memory size is supported */
        bool hasICReference;       /**< \brief The IC reference is supported */
        unsigned char ICReference; /**< \brief The IC reference */
        int blockSize;             /**< \brief The block size in bytes */
        int nbBlocks;              /**< \brief The number of blocks */
        unsigned char AFI;         /**< \brief The Application Family Identifier */
        unsigned char DSFID;       /**< \brief The Data Storage Format Identifier */
    };

    /**
     * \brief Put the card in the quiet state: it no longer answers to the inventory, until it leaves
     * the field or it is reset.
     */
    virtual void stayQuiet() = 0;

    /**
     * \brief Read a block.
     * \param block The block number.
     * \param le The number of bytes to read, 0xff at most. 0 for the size of the block.
     */
    virtual ByteVector readBlock(size_t block, size_t le = 0) = 0;

    /**
     * \brief Write a block.
     * \param block The block number.
     * \param data The data, of the size of the block.
     */
    virtual void writeBlock(size_t block, const ByteVector &data) = 0;

    /**
     * \brief Make a block read only. This can't be undone.
     */
    virtual void lockBlock(size_t block) = 0;

    /**
     * \brief Write the Application Family Identifier, that selects which cards answer to an inventory.
     */
    virtual void writeAFI(size_t afi) = 0;

    /**
     * \brief Make the AFI read only. This can't be undone.
     */
    virtual void lockAFI() = 0;

    /**
     * \brief Write the Data Storage Format Identifier, that tells how the memory is organized.
     */
    virtual void writeDSFID(size_t dsfid) = 0;

    /**
     * \brief Make the DSFID read only. This can't be undone.
     */
    virtual void lockDSFID() = 0;

    /**
     * \brief Get the information of the card. The has fields tell which other ones are available.
     */
    virtual SystemInformation getSystemInformation() = 0;

    /**
     * \brief Get the lock status of a block.
     * \return The status byte of the card: the bit 0 is set if the block is locked.
     */
    virtual unsigned char getSecurityStatus(size_t block) = 0;

    /**
     * \brief Send a command that is specific to the chips of a manufacturer. Only some
     * readers can do it, the other ones throw.
     * \param command The command code, A0h to DFh.
     * \param manufacturer The manufacturer code. The card must be from this manufacturer:
     * the same code can be harmless for a chip and destroy another one.
     * \param parameters What follows the identifier in the command.
     * \param option The option flag of the command.
     * \param addressed Send the command to this card only. If not, the identifier isn't
     * read nor checked: all the cards of the manufacturer receive the command.
     * \return The answer of the card. The reader can have removed its flags.
     */
    virtual ByteVector sendCustomCommand(unsigned char command, unsigned char manufacturer,
                                         const ByteVector &parameters = {},
                                         bool option = false, bool addressed = true);
};
}

#endif
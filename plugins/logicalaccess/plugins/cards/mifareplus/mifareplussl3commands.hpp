/**
 * \file mifareplussl3commands.hpp
 * \author Xavier S. <xavier.schmerber@gmail.com>
 * \brief MifarePlus SL3 commands.
 */

#ifndef LOGICALACCESS_MIFAREPLUSSL3COMMANDS_HPP
#define LOGICALACCESS_MIFAREPLUSSL3COMMANDS_HPP

#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/plugins/cards/mifare/mifareaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarecommands.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL3Auth.hpp>

namespace logicalaccess
{
#define CMD_MIFAREPLUSSL3 "MifarePlusSL3"

/**
 * Commands and answers are always MACed. An answer whose MAC is wrong throws and ends the
 * session, like any other error.
 */
class LLA_CARDS_MIFAREPLUS_API MifarePlusSL3Commands_NEW : public Commands
{
  public:
    MifarePlusSL3Commands_NEW()
        : Commands(CMD_MIFAREPLUSSL3)
    {
    }

    explicit MifarePlusSL3Commands_NEW(std::string ct)
        : Commands(ct)
    {
    }

    /**
     * Start a new session with the key of a sector.
     */
    bool authenticate(int sector, std::shared_ptr<AES128Key> key, MifareKeyType type);

    /**
     * Authenticate for another sector or key in the current session.
     */
    bool followingAuthenticate(int sector, std::shared_ptr<AES128Key> key,
                               MifareKeyType type);

    void resetAuth();

    /**
     * Read consecutive blocks, 15 at most.
     *
     * \param encrypted Whether the data are encrypted between the card and the library.
     * The card can refuse plain communication (byte 5 of the sector trailer).
     */
    virtual ByteVector readBlocks(uint16_t blockno, uint8_t count, bool encrypted = true);

    /**
     * Write a block of 16 bytes.
     */
    virtual void writeBlock(uint16_t blockno, const ByteVector &data,
                            bool encrypted = true);

    /**
     * Change a key of a sector. The access conditions of the sector must allow it with
     * the key of the current session.
     */
    virtual void changeKey(int sector, MifareKeyType type,
                           std::shared_ptr<AES128Key> newKey);

    /**
     * Read data without encryption. The length is rounded up to whole blocks.
     */
    virtual ByteVector readBinaryPlain(unsigned char blockno, size_t len);

  private:
    MifarePlusSL3Auth &session();

    std::unique_ptr<MifarePlusSL3Auth> auth_;
};
}

#endif /* LOGICALACCESS_MIFAREPLUSSL3COMMANDS_HPP*/

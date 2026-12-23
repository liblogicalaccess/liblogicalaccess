/**
 * \file tagitcommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Tag-It commands.
 */

#ifndef LOGICALACCESS_TAGITCOMMANDS_HPP
#define LOGICALACCESS_TAGITCOMMANDS_HPP

#include <cstdint>

#include <logicalaccess/key.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693commands.hpp>
#include <logicalaccess/plugins/cards/tagit/lla_cards_tagit_api.hpp>

namespace logicalaccess
{
/**
 * \brief The Tag-It commands base class.
 */
class LLA_CARDS_TAGIT_API TagItCommands
{
  public:
    /**
     * \brief Get if a block is locked.
     * \param block The block number.
     * \return True if the block is locked, false otherwise.
     */
    static bool isLocked(std::shared_ptr<ISO15693Commands> cmd, unsigned char block);

    /**
     * \brief Write a locked block of a Tag-it HF-I Pro with its password. The password is
     * the block 11, which must be written then locked before.
     * \param block The block number.
     * \param password The password, sent least significant byte first.
     * \param data The 4 bytes to write.
     */
    static void writeBlockWithPassword(std::shared_ptr<ISO15693Commands> cmd,
                                       unsigned char block, uint32_t password,
                                       const ByteVector &data);

    /**
     * \brief Kill a Tag-it HF-I Pro. It will NEVER answer again.
     * \param password The password, see writeBlockWithPassword.
     */
    static void kill(std::shared_ptr<ISO15693Commands> cmd, uint32_t password);
};
}

#endif
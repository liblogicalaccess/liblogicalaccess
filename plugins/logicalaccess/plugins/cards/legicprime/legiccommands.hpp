/**
 * \file legiccommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic commands.
 */

#ifndef LOGICALACCESS_LEGICCOMMANDS_HPP
#define LOGICALACCESS_LEGICCOMMANDS_HPP

#include <string>
#include <vector>

#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/cards/legicprime/lla_cards_legicprime_api.hpp>

namespace logicalaccess
{
#define CMD_LEGIC "Legic"

/**
 * \brief What the LEGIC chip of a reader says about a segment.
 */
struct LLA_CARDS_LEGICPRIME_API LegicSegmentInfo
{
    unsigned int index; /**< \brief The segment number, from 1. */
    size_t length;      /**< \brief The data length, in bytes. */
    ByteVector stamp;   /**< \brief The stamp, empty if unknown. */
};

/**
 * \brief The commands for LEGIC cards (Prime and Advant), on a reader with a LEGIC chip.
 *
 * The segment functions throw a CardException (FUNCTION_NOT_SUPPORTED) until a reader
 * implements them.
 */
class LLA_CARDS_LEGICPRIME_API LegicCommands : public Commands
{
  public:
    LegicCommands();

    explicit LegicCommands(std::string ct);

    /**
     * \brief Exchange a command with the LEGIC chip of the reader.
     * \param command The command, as in the documentation of the LEGIC chip.
     * \param timeout The timeout given to the reader, in milliseconds.
     * \return The answer of the LEGIC chip.
     */
    virtual ByteVector transceive(const ByteVector &command,
                                  unsigned int timeout = 3000) = 0;

    /**
     * \brief List the segments of the card.
     */
    virtual std::vector<LegicSegmentInfo> listSegments();

    /**
     * \brief Select the segment to read.
     * \param index The segment number, from 1.
     */
    virtual void selectSegment(unsigned int index);

    /**
     * \brief Read the selected segment.
     * \param offset The offset in the data.
     * \param length The count of bytes to read.
     */
    virtual ByteVector readSegment(size_t offset, size_t length);
};
}

#endif

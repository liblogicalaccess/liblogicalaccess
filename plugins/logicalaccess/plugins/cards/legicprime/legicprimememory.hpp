/**
 * \file legicprimememory.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Prime memory decoder.
 */

#ifndef LOGICALACCESS_LEGICPRIMEMEMORY_HPP
#define LOGICALACCESS_LEGICPRIMEMEMORY_HPP

#include <cstdint>
#include <string>
#include <vector>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/cards/legicprime/lla_cards_legicprime_api.hpp>

namespace logicalaccess
{
/**
 * \brief A segment of a Legic Prime card. The data is in clear.
 */
struct LLA_CARDS_LEGICPRIME_API LegicPrimeSegment
{
    unsigned int index;  /**< \brief The segment number, from 1. */
    size_t address;      /**< \brief The address of the data, without the header. */
    bool valid;          /**< \brief False if the segment was deleted. */
    bool last;           /**< \brief True for the last segment of the card. */
    bool readProtected;  /**< \brief True if LEGIC readers need the stamp to read it. */
    unsigned char wrp;   /**< \brief Count of write protected bytes. */
    unsigned char wrc;   /**< \brief Length of the stamp. */
    bool crcValid;       /**< \brief True if the CRC of the header is right. */
    ByteVector data;     /**< \brief The data, which starts with the stamp. */

    /**
     * \brief Get the stamp: the first bytes of the data, that identify the owner.
     * \return The stamp, empty if the header doesn't give its length.
     */
    ByteVector getStamp() const;
};

/**
 * \brief Decode the memory of a Legic Prime card (MIM22, MIM256 or MIM1024).
 *
 * The layout is the one published by H. Ploetz and K. Nohl in "Peeling Away Layers of an
 * RFID Security System". The memory is never modified.
 */
class LLA_CARDS_LEGICPRIME_API LegicPrimeMemory
{
  public:
    /**
     * \brief What the card is used for.
     */
    enum TokenType
    {
        TT_NEW,         /**< \brief New card, without content. */
        TT_UNSEGMENTED, /**< \brief Card with a single segment (IM). */
        TT_SEGMENTED,   /**< \brief Card with several segments (IM-S). */
        TT_MASTER       /**< \brief Master token (GAM, SAM, IAM or XAM). */
    };

    /**
     * \brief Decode a memory image, as it is on the card.
     * \param image The whole memory: 22, 256 or 1024 bytes.
     *
     * An exception is thrown if the size or the CRC of the identifier is wrong, or if a
     * segment doesn't fit in the memory.
     */
    explicit LegicPrimeMemory(const ByteVector &image);

    /**
     * \brief Get the identifier: manufacturer code, then serial number.
     */
    const ByteVector &getUID() const
    {
        return d_uid;
    }

    /**
     * \brief Get the decremental field, which gives the type of the token.
     */
    uint16_t getDCF() const
    {
        return d_dcf;
    }

    TokenType getTokenType() const
    {
        return d_tokenType;
    }

    /**
     * \brief Get the memory size, in bytes.
     */
    size_t getSize() const
    {
        return d_size;
    }

    /**
     * \brief Get the segments, including the deleted ones. An unsegmented card has one
     * segment. New cards, master tokens and MIM22 have none.
     */
    const std::vector<LegicPrimeSegment> &getSegments() const
    {
        return d_segments;
    }

    /**
     * \brief Calculate the CRC-8 used for the identifier and the segment headers.
     */
    static unsigned char calculateCRC(const ByteVector &data);

  private:
    void readUnsegmented(const ByteVector &image);
    void readSegments(const ByteVector &image);

    ByteVector d_uid;
    uint16_t d_dcf;
    TokenType d_tokenType;
    size_t d_size;
    std::vector<LegicPrimeSegment> d_segments;
};
}

#endif

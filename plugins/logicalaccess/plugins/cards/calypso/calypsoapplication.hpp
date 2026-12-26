/**
 * \file calypsoapplication.hpp
 * \brief Calypso application and file informations.
 */

#ifndef LOGICALACCESS_CALYPSOAPPLICATION_HPP
#define LOGICALACCESS_CALYPSOAPPLICATION_HPP

#include <logicalaccess/plugins/cards/calypso/lla_cards_calypso_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

#include <cstdint>
#include <vector>

namespace logicalaccess
{
enum class CalypsoProduct
{
    UNKNOWN,
    PRIME_REVISION_1, /**< No application informations, other than the ones of the ATR */
    PRIME_REVISION_2,
    PRIME_REVISION_3,
    LIGHT,
    BASIC
};

/**
 * \brief What a card tells about a Calypso application when it is selected.
 */
struct LLA_CARDS_CALYPSO_API CalypsoApplication
{
    /**
     * \brief Parse the answer to the selection of an application.
     * \param fci The answer, without its status.
     */
    static CalypsoApplication fromFCI(const ByteVector &fci);

    /**
     * \brief Is it the ATR of a card with a Calypso application? Only some cards have one,
     * mostly on contact readers. A Calypso SAM isn't such a card.
     */
    static bool isCalypsoATR(const ByteVector &atr);

    /**
     * \brief Parse the ATR of a Calypso Prime revision 1, which has no other informations.
     */
    static CalypsoApplication fromATR(const ByteVector &atr);

    /**
     * \brief The name of the application (AID). Empty from an ATR.
     */
    ByteVector name;

    /**
     * \brief The serial number, on 8 bytes, as it is used to diversify the keys. In some
     * cards the first two bytes are a validity date.
     */
    ByteVector serialNumber;

    /**
     * \brief Buffer size, platform, type, subtype, software issuer, version and revision.
     */
    ByteVector startupInfo;

    CalypsoProduct product = CalypsoProduct::UNKNOWN;

    /**
     * \brief Is the application invalidated? It can still be read.
     */
    bool invalidated = false;

    bool hasPIN         = false;
    bool hasStoredValue = false;

    /**
     * \brief Are the sessions with signatures of 8 bytes supported?
     */
    bool hasExtendedMode = false;

    /**
     * \brief Is the public key authentication (Prime PKI) supported?
     */
    bool hasPKI = false;
};

enum class CalypsoFileType : unsigned char
{
    DIRECTORY          = 0x00,
    BINARY             = 0x01,
    LINEAR             = 0x02,
    CYCLIC             = 0x04,
    SIMULATED_COUNTERS = 0x08,
    COUNTERS           = 0x09
};

/**
 * \brief The properties of a file.
 */
struct LLA_CARDS_CALYPSO_API CalypsoFile
{
    /**
     * \brief Parse the answer to the selection of a file.
     * \param data The answer, without its status.
     * \param product The product, as the format isn't the same for all of them.
     */
    static CalypsoFile fromFCP(const ByteVector &data, CalypsoProduct product);

    /**
     * \brief Parse a list of files.
     */
    static std::vector<CalypsoFile> fromList(const ByteVector &data);

    unsigned short id     = 0;
    unsigned char shortId = 0; /**< Short identifier (SFI), or 0 if there is none */
    CalypsoFileType type  = CalypsoFileType::DIRECTORY;

    /**
     * \brief The size of a record, or of the whole file if it is binary.
     */
    unsigned short recordSize  = 0;
    unsigned char recordsCount = 0;

    /// Only from the selection of the file, else empty.
    ///@{
    ByteVector accessConditions; /**< One for each group of commands */
    ByteVector keyIndexes;       /**< One for each group of commands */
    ///@}
};
}

#endif /* LOGICALACCESS_CALYPSOAPPLICATION_HPP */

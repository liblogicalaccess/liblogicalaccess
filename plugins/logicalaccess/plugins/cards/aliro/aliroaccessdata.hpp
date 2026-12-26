/**
 * \file aliroaccessdata.hpp
 * \brief Access rights of an Aliro document.
 */

#ifndef LOGICALACCESS_ALIROACCESSDATA_HPP
#define LOGICALACCESS_ALIROACCESSDATA_HPP

#include <logicalaccess/plugins/cards/aliro/alirocbor.hpp>

namespace logicalaccess
{
/**
 * \brief The time of the reader, in seconds since 1970.
 */
struct LLA_CARDS_ALIRO_API AliroTime
{
    bool known    = false;
    int64_t utc   = 0;
    int64_t local = 0; /**< The same with the time zone added */

    /// The time of the computer.
    static AliroTime now();
    /// A reader without a clock.
    static AliroTime unknown();
    static AliroTime fromUTC(int64_t utc, int64_t offset = 0);
};

/**
 * \brief What the reader is about to do.
 */
enum class AliroAction : unsigned char
{
    SECURE                      = 0,
    UNSECURE                    = 1,
    TOGGLE                      = 2,
    MOMENTARY_UNSECURE          = 3, /**< Usual opening of a door */
    EXTENDED_MOMENTARY_UNSECURE = 4,
    PAYMENT                     = 5
};

/**
 * \brief When a rule applies.
 */
struct LLA_CARDS_ALIRO_API AliroSchedule
{
    enum class Pattern : unsigned char
    {
        NONE                = 0, /**< One period, from start to end */
        DAILY               = 1,
        WEEKLY              = 2,
        MONTHLY_BY_WEEKDAY  = 3,
        MONTHLY_BY_DATE     = 4,
        YEARLY_BY_WEEKDAY   = 5,
        YEARLY_BY_DATE      = 6,
        YEARLY_BY_WEEK      = 7,
        YEARLY_BY_MONTHWEEK = 8
    };

    enum class State
    {
        ACTIVE,
        INACTIVE,
        UNKNOWN /**< No clock, or a monthly or yearly pattern: not supported */
    };

    uint32_t start = 0;
    bool hasEnd    = false;
    uint32_t end   = 0; /**< Not included */
    bool isUTC     = false;

    Pattern pattern   = Pattern::NONE;
    uint32_t duration = 0; /**< Of each event, in seconds */
    uint32_t mask     = 0;
    uint32_t interval = 0;
    int ordinal       = 0;

    State getState(const AliroTime &time) const;
};

struct LLA_CARDS_ALIRO_API AliroAccessRule
{
    bool hasActions        = false;
    uint32_t actions       = 0; /**< Bits numbered by AliroAction */
    bool hasAllowSchedules = false;
    uint32_t allowSchedules = 0;
    bool hasDenySchedules   = false;
    uint32_t denySchedules  = 0;
};

/**
 * \brief The access rights given by one element of an access document.
 */
struct LLA_CARDS_ALIRO_API AliroAccessData
{
    ByteVector id; /**< Of the user or credential, or empty */
    std::vector<AliroAccessRule> rules;
    std::vector<AliroSchedule> schedules;

    /**
     * \brief It refers to rules stored in the reader, or has access extensions: they are not
     * supported, so that nothing is allowed.
     */
    bool hasUnsupportedConditions = false;

    /**
     * \brief Read an element. Throws if it is malformed or has an unknown version.
     */
    static AliroAccessData fromElement(const CborValue &element);

    /**
     * \brief Check if an action is allowed now. What isn't understood never allows it.
     */
    bool isAllowed(AliroAction action, const AliroTime &time = AliroTime::now()) const;
};
}

#endif /* LOGICALACCESS_ALIROACCESSDATA_HPP */

/**
 * \file aliroaccessdata.cpp
 * \brief Access rights of an Aliro document.
 */

#include <logicalaccess/plugins/cards/aliro/aliroaccessdata.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <ctime>
#include <limits>

namespace logicalaccess
{
namespace
{
constexpr int64_t DAY = 24 * 60 * 60;

constexpr int64_t KEY_VERSION           = 0;
constexpr int64_t KEY_ID                = 1;
constexpr int64_t KEY_RULES             = 2;
constexpr int64_t KEY_SCHEDULES         = 3;
constexpr int64_t KEY_READER_RULES      = 4;
constexpr int64_t KEY_ACCESS_EXTENSIONS = 6;

constexpr size_t MAX_ITEMS = 8;

void check(bool condition)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException,
                              "Bad access data in the Aliro document.");
}

uint32_t toUint32(const CborValue &value)
{
    const auto number = value.getUnsigned();
    check(number <= (std::numeric_limits<uint32_t>::max)());
    return static_cast<uint32_t>(number);
}

/// 0 for Monday. The first of January 1970 was a Thursday.
int64_t getWeekday(int64_t day)
{
    return (day + 3) % 7;
}

int64_t getWeek(int64_t day)
{
    return (day + 3) / 7;
}

AliroSchedule parseSchedule(const CborValue &data)
{
    AliroSchedule schedule;
    schedule.start = toUint32(data.get(0));
    if (const auto end = data.find(1))
    {
        schedule.hasEnd = true;
        schedule.end    = toUint32(*end);
    }
    if (const auto recurrence = data.find(2))
    {
        const auto &fields = recurrence->getArray();
        check(fields.size() == 5);
        schedule.duration  = toUint32(fields[0]);
        schedule.mask      = toUint32(fields[1]);
        const auto pattern = toUint32(fields[2]);
        check(pattern >= 1 && pattern <= 8);
        schedule.pattern   = static_cast<AliroSchedule::Pattern>(pattern);
        schedule.interval  = toUint32(fields[3]);
        const auto ordinal = fields[4].getInteger();
        check(schedule.interval <= 0xFF && ordinal >= -53 && ordinal <= 53);
        schedule.ordinal = static_cast<int>(ordinal);
    }
    else
        check(schedule.hasEnd);
    schedule.isUTC = (data.get(3).getUnsigned() & 0x01) != 0;
    return schedule;
}

AliroAccessRule parseRule(const CborValue &data)
{
    AliroAccessRule rule;
    const auto read = [&data](int64_t key, bool &present, uint32_t &value) {
        const auto field = data.find(key);
        present          = field != nullptr;
        value            = field ? toUint32(*field) : 0;
    };
    read(0, rule.hasActions, rule.actions);
    read(1, rule.hasAllowSchedules, rule.allowSchedules);
    read(2, rule.hasDenySchedules, rule.denySchedules);
    check(rule.hasActions || rule.hasAllowSchedules || rule.hasDenySchedules);
    return rule;
}

/// Get the state of a list of schedules: active if one of them is.
AliroSchedule::State getState(const std::vector<AliroSchedule> &schedules, uint32_t selected,
                              const AliroTime &time)
{
    bool isActive = false;
    for (size_t i = 0; i < 32; ++i)
    {
        if (!(selected >> i & 1))
            continue;
        const auto state =
            i < schedules.size() ? schedules[i].getState(time) : AliroSchedule::State::UNKNOWN;
        if (state == AliroSchedule::State::UNKNOWN)
            return state;
        isActive = isActive || state == AliroSchedule::State::ACTIVE;
    }
    return isActive ? AliroSchedule::State::ACTIVE : AliroSchedule::State::INACTIVE;
}
}

AliroTime AliroTime::now()
{
    const std::time_t utc = std::time(nullptr);
    std::tm local         = {};
#ifdef _WIN32
    const bool success = localtime_s(&local, &utc) == 0;
#else
    const bool success = localtime_r(&utc, &local) != nullptr;
#endif
    if (!success)
        return unknown();

    // Days since 1970, counted from March so that February ends the year.
    const int64_t year  = local.tm_year + 1900LL - (local.tm_mon < 2 ? 1 : 0);
    const int64_t month = (local.tm_mon + 10) % 12;
    const int64_t days  = year * 365 + year / 4 - year / 100 + year / 400 +
                         (month * 153 + 2) / 5 + local.tm_mday - 1 - 719468;
    const int64_t seconds = local.tm_hour * 3600LL + local.tm_min * 60LL + local.tm_sec;
    return fromUTC(utc, days * DAY + seconds - utc);
}

AliroTime AliroTime::unknown()
{
    return AliroTime();
}

AliroTime AliroTime::fromUTC(int64_t utc, int64_t offset)
{
    AliroTime time;
    time.known = true;
    time.utc   = utc;
    time.local = utc + offset;
    return time;
}

AliroSchedule::State AliroSchedule::getState(const AliroTime &time) const
{
    if (!time.known)
        return State::UNKNOWN;
    const int64_t current = isUTC ? time.utc : time.local;
    const int64_t first   = start;
    if (pattern != Pattern::NONE && pattern != Pattern::DAILY && pattern != Pattern::WEEKLY)
        return State::UNKNOWN;
    if (pattern != Pattern::NONE && interval == 0)
        return State::UNKNOWN;
    if (current < first || (hasEnd && current >= end))
        return State::INACTIVE;

    const auto toState = [](bool active) { return active ? State::ACTIVE : State::INACTIVE; };
    if (pattern == Pattern::NONE)
        return toState(hasEnd);

    // The first event starts at the start of the schedule.
    if (current - first < duration)
        return State::ACTIVE;
    if (pattern == Pattern::DAILY)
        return toState((current - first) % (interval * DAY) < duration);

    // Look for the events that may not be finished.
    const int64_t firstDay = first / DAY;
    for (int64_t day = current / DAY; day > firstDay; --day)
    {
        const int64_t elapsed = current - (day * DAY + first % DAY);
        if (elapsed >= duration)
            break;
        if (elapsed >= 0 && (mask >> getWeekday(day) & 1) &&
            (getWeek(day) - getWeek(firstDay)) % interval == 0)
            return State::ACTIVE;
    }
    return State::INACTIVE;
}

AliroAccessData AliroAccessData::fromElement(const CborValue &element)
{
    EXCEPTION_ASSERT_WITH_LOG(element.get(KEY_VERSION).getUnsigned() == 1,
                              LibLogicalAccessException,
                              "Unknown version of the Aliro access data.");
    AliroAccessData data;
    if (const auto id = element.find(KEY_ID))
        data.id = id->getBytes();
    if (const auto rules = element.find(KEY_RULES))
    {
        check(!rules->getArray().empty() && rules->getArray().size() <= MAX_ITEMS);
        for (const auto &rule : rules->getArray())
            data.rules.push_back(parseRule(rule));
    }
    if (const auto schedules = element.find(KEY_SCHEDULES))
    {
        check(!schedules->getArray().empty() && schedules->getArray().size() <= MAX_ITEMS);
        for (const auto &schedule : schedules->getArray())
            data.schedules.push_back(parseSchedule(schedule));
    }
    data.hasUnsupportedConditions =
        element.find(KEY_READER_RULES) || element.find(KEY_ACCESS_EXTENSIONS);
    return data;
}

bool AliroAccessData::isAllowed(AliroAction action, const AliroTime &time) const
{
    if (hasUnsupportedConditions)
        return false;
    if (rules.empty())
        return true;
    return std::any_of(rules.begin(), rules.end(), [&](const AliroAccessRule &rule) {
        if (rule.hasActions && !(rule.actions >> static_cast<unsigned int>(action) & 1))
            return false;
        if (rule.hasDenySchedules && getState(schedules, rule.denySchedules, time) !=
                                         AliroSchedule::State::INACTIVE)
            return false;
        return !rule.hasAllowSchedules || getState(schedules, rule.allowSchedules, time) ==
                                              AliroSchedule::State::ACTIVE;
    });
}
}

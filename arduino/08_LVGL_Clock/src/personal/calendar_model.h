#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include "lunar_data.h"

namespace birthday {

inline constexpr int MinYear = 1901, MaxYear = 2100;
inline constexpr int LunarFirst = 2024, LunarLast = 2050;
enum class Kind : uint8_t { Event, Solar, Lunar, Leap };

struct Date {
    int year{}, month{}, day{};
    constexpr bool operator==(const Date& other) const {
        return year == other.year && month == other.month && day == other.day;
    }
};

struct LunarDate {
    int month{}, day{};
    bool leap{};
    constexpr bool operator==(const LunarDate& other) const {
        return month == other.month && day == other.day && leap == other.leap;
    }
};

struct EntryDate {
    Kind kind{};
    int year{}, month{}, day{};
};

constexpr int daysInMonth(int year, int month) {
    if (month == 2) return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0) ? 29 : 28;
    return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

constexpr bool valid(Date d) {
    return d.year >= MinYear && d.year <= MaxYear && d.month >= 1 && d.month <= 12 &&
           d.day >= 1 && d.day <= daysInMonth(d.year, d.month);
}

constexpr int ordinal(Date date) {
    const int previous = date.year - 1;
    int days = 365 * previous + previous / 4 - previous / 100 + previous / 400 - 719162;
    for (int month = 1; month < date.month; ++month) days += daysInMonth(date.year, month);
    return days + date.day - 1;
}

constexpr int weekday(Date date) { return ((ordinal(date) + 3) % 7 + 7) % 7; }

inline int number(std::string_view text) {
    int value = 0;
    for (char digit : text) {
        if (digit < '0' || digit > '9') return -1;
        value = value * 10 + digit - '0';
    }
    return value;
}

inline Date parseDate(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return {};
    Date date{number(text.substr(0,4)),number(text.substr(5,2)),number(text.substr(8,2))};
    return valid(date) ? date : Date{};
}

constexpr bool validEntryDate(EntryDate date) {
    switch (date.kind) {
        case Kind::Event: return valid({date.year,date.month,date.day});
        case Kind::Solar: return valid({2028,date.month,date.day});
        case Kind::Lunar:
        case Kind::Leap: return date.month >= 1 && date.month <= 12 && date.day >= 1 && date.day <= 30;
    }
    return false;
}

inline LunarDate lunar(Date date) {
    if (!valid(date) || date.year < LunarFirst || date.year > LunarLast) return {};
    const int day = ordinal(date);
    size_t lower = 0, upper = sizeof(lunarMonths) / sizeof(lunarMonths[0]);
    while (lower < upper) {
        const size_t mid = (lower + upper) / 2;
        if (lunarMonths[mid].ordinal <= day) lower = mid + 1;
        else upper = mid;
    }
    if (!lower) return {};
    const auto& month = lunarMonths[lower - 1];
    return {month.month, day - month.ordinal + 1, month.leap};
}

inline bool occurs(EntryDate entry, Date date, LunarDate moon) {
    if (entry.kind == Kind::Event || entry.kind == Kind::Solar) {
        return (entry.kind == Kind::Solar || entry.year == date.year) &&
            entry.month == date.month && entry.day == date.day;
    }
    return moon.month != 0 && moon.leap == (entry.kind == Kind::Leap) &&
        moon.month == entry.month && moon.day == entry.day;
}

inline bool occurs(EntryDate entry, Date date) { return occurs(entry,date,lunar(date)); }

// Return -1 for a past event or a recurrence outside the supported calendar.
constexpr int daysUntil(EntryDate entry, Date today) {
    if (!valid(today) || !validEntryDate(entry)) return -1;
    const int start = ordinal(today);
    if (entry.kind == Kind::Event) {
        const int distance = ordinal({entry.year, entry.month, entry.day}) - start;
        return distance < 0 ? -1 : distance;
    }
    if (entry.kind == Kind::Solar) {
        for (int year = today.year; year <= MaxYear; ++year) {
            const Date date{year, entry.month, entry.day};
            if (valid(date) && ordinal(date) >= start) return ordinal(date) - start;
        }
        return -1;
    }
    const int earliest = ordinal({LunarFirst, 1, 1});
    const int end = ordinal({LunarLast, 12, 31}) + 1;
    constexpr size_t count = sizeof(lunarMonths) / sizeof(lunarMonths[0]);
    for (size_t i = 0; i < count; ++i) {
        const auto &month = lunarMonths[i];
        const int nextMonth = i + 1 < count ? lunarMonths[i + 1].ordinal : end;
        const int occurrence = month.ordinal + entry.day - 1;
        if (month.month == entry.month && month.leap == (entry.kind == Kind::Leap) &&
            occurrence >= earliest && occurrence >= start && occurrence < nextMonth && occurrence < end)
            return occurrence - start;
    }
    return -1;
}

constexpr int dateCode(Date date) {
    return date.year * 10000 + date.month * 100 + date.day;
}

constexpr bool shouldChime(Date today, bool enabled, bool birthday, int lastPlayedDay) {
    return enabled && birthday && valid(today) && dateCode(today) != lastPlayedDay;
}

} // namespace birthday

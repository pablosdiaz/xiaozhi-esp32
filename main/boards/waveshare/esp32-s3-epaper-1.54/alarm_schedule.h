#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Pure wake-up schedule maths, kept free of ESP-IDF so it can be tested on the host.
// Every timestamp is local time in seconds, the convention Ota uses for the system clock.
namespace alarm_schedule {

constexpr int64_t kSecondsPerDay = 24 * 60 * 60;
// Anything before 2025-01-01 means the clock was never synchronised.
constexpr int64_t kFirstValidTime = 1735689600;

enum class Repeat : int { kOnce = 0, kDaily = 1, kWeekdays = 2, kWeekends = 3 };

inline std::optional<Repeat> ParseRepeat(std::string_view text) {
    if (text == "once")
        return Repeat::kOnce;
    if (text == "daily")
        return Repeat::kDaily;
    if (text == "weekdays")
        return Repeat::kWeekdays;
    if (text == "weekends")
        return Repeat::kWeekends;
    return std::nullopt;
}

inline const char* RepeatText(Repeat repeat) {
    switch (repeat) {
        case Repeat::kDaily:
            return "todos los días";
        case Repeat::kWeekdays:
            return "de lunes a viernes";
        case Repeat::kWeekends:
            return "sábados y domingos";
        default:
            return "una sola vez";
    }
}

// 0 = Sunday. 1970-01-01 was a Thursday.
inline int Weekday(int64_t time) { return static_cast<int>((time / kSecondsPerDay + 4) % 7); }

inline const char* WeekdayName(int weekday) {
    static const char* const names[] = {"domingo", "lunes",   "martes", "miércoles",
                                        "jueves",  "viernes", "sábado"};
    return names[weekday];
}

inline bool RunsOn(Repeat repeat, int weekday) {
    const bool weekend = weekday == 0 || weekday == 6;
    return repeat == Repeat::kOnce || repeat == Repeat::kDaily ||
           (repeat == Repeat::kWeekends) == weekend;
}

// First occurrence strictly after `now`.
inline int64_t NextOccurrence(int64_t now, int hour, int minute, Repeat repeat) {
    const int64_t midnight = now - now % kSecondsPerDay;
    for (int day = 0;; ++day) {
        const int64_t time = midnight + day * kSecondsPerDay + hour * 3600 + minute * 60;
        if (time > now && RunsOn(repeat, Weekday(time))) {
            return time;
        }
    }
}

inline std::string TimeText(int64_t time) {
    const int minutes = static_cast<int>(time % kSecondsPerDay / 60);
    std::string text = "00:00";
    text[0] += minutes / 600;
    text[1] += minutes / 60 % 10;
    text[3] += minutes % 60 / 10;
    text[4] += minutes % 10;
    return text;
}

// "hoy", "mañana" or the weekday name.
inline std::string DayText(int64_t now, int64_t time) {
    const int64_t days = time / kSecondsPerDay - now / kSecondsPerDay;
    if (days == 0)
        return "hoy";
    if (days == 1)
        return "mañana";
    return WeekdayName(Weekday(time));
}

}  // namespace alarm_schedule

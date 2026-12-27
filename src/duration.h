#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace pilot {

struct DurationParts {
    uint32_t hours = 0;
    uint32_t mins  = 0;
    uint32_t secs  = 0;
    uint32_t ms    = 0;

    bool operator==(const DurationParts& o) const noexcept {
        return hours == o.hours && mins == o.mins && secs == o.secs && ms == o.ms;
    }
    bool operator!=(const DurationParts& o) const noexcept { return !(*this == o); }
};

inline constexpr uint32_t kMaxHours = 999;
inline constexpr uint32_t kMaxMins  = 999;
inline constexpr uint32_t kMaxSecs  = 999;
inline constexpr uint32_t kMaxMs    = 999999;

inline DurationParts clamp_duration(DurationParts d) noexcept {
    d.hours = std::min(d.hours, kMaxHours);
    d.mins  = std::min(d.mins,  kMaxMins);
    d.secs  = std::min(d.secs,  kMaxSecs);
    d.ms    = std::min(d.ms,    kMaxMs);
    return d;
}

inline uint64_t duration_to_ms(const DurationParts& raw) noexcept {
    const DurationParts d = clamp_duration(raw);
    return static_cast<uint64_t>(d.hours) * 3600000ULL
         + static_cast<uint64_t>(d.mins)  * 60000ULL
         + static_cast<uint64_t>(d.secs)  * 1000ULL
         + static_cast<uint64_t>(d.ms);
}

inline uint64_t effective_interval_ms(const DurationParts& raw) noexcept {
    const uint64_t total = duration_to_ms(raw);
    return total < 1ULL ? 1ULL : total;
}

inline std::string format_duration_compact(const DurationParts& raw) {
    const uint64_t total = duration_to_ms(raw);
    if (total == 0) return "0 ms";
    const uint64_t h = total / 3600000ULL;
    const uint64_t m = (total % 3600000ULL) / 60000ULL;
    const uint64_t s = (total % 60000ULL) / 1000ULL;
    const uint64_t ms = total % 1000ULL;

    std::string out;
    auto add = [&](uint64_t v, const char* unit) {
        if (v == 0) return;
        if (!out.empty()) out += ' ';
        out += std::to_string(v);
        out += unit;
    };
    add(h, "h");
    add(m, "m");
    add(s, "s");
    add(ms, "ms");
    return out;
}

} // namespace pilot

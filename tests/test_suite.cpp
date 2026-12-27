#include "data_folder.h"
#include "duration.h"
#include "settings.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_duration_math() {
    using namespace pilot;

    CHECK(duration_to_ms(DurationParts{ 0, 0, 0, 0 }) == 0ULL);
    CHECK(effective_interval_ms(DurationParts{ 0, 0, 0, 0 }) == 1ULL);
    CHECK(duration_to_ms(DurationParts{ 0, 0, 0, 100 }) == 100ULL);
    CHECK(effective_interval_ms(DurationParts{ 0, 0, 0, 100 }) == 100ULL);
    CHECK(duration_to_ms(DurationParts{ 0, 0, 1, 500 }) == 1500ULL);
    CHECK(duration_to_ms(DurationParts{ 0, 2, 3, 4 }) == 123004ULL);
    CHECK(duration_to_ms(DurationParts{ 1, 1, 1, 1 }) == 3661001ULL);

    // Clamping & overflow safety
    const DurationParts huge{ 50000, 50000, 50000, 99999999 };
    const DurationParts clamped = clamp_duration(huge);
    CHECK(clamped.hours == kMaxHours);
    CHECK(clamped.mins  == kMaxMins);
    CHECK(clamped.secs  == kMaxSecs);
    CHECK(clamped.ms    == kMaxMs);
    const uint64_t expectedHuge =
        static_cast<uint64_t>(kMaxHours) * 3600000ULL +
        static_cast<uint64_t>(kMaxMins)  * 60000ULL +
        static_cast<uint64_t>(kMaxSecs)  * 1000ULL +
        static_cast<uint64_t>(kMaxMs);
    CHECK(duration_to_ms(huge) == expectedHuge);

    // Compact formatting
    CHECK(format_duration_compact(DurationParts{ 0, 0, 0, 0 }) == "0 ms");
    CHECK(format_duration_compact(DurationParts{ 0, 0, 0, 250 }) == "250ms");
    CHECK(format_duration_compact(DurationParts{ 0, 0, 2, 500 }) == "2s 500ms");
    CHECK(format_duration_compact(DurationParts{ 1, 5, 0, 0 }) == "1h 5m");
}

void test_settings_defaults_and_roundtrip() {
    using namespace pilot;

    const AppSettings def = default_settings();
    CHECK(def.click_interval == (DurationParts{ 0, 0, 0, 100 }));
    CHECK(def.mouse_button == MouseButton::Left);
    CHECK(def.click_amount == 100);
    CHECK(!def.infinite_clicking);

    CHECK(def.target_key_vk == 'E');
    CHECK(def.press_interval == (DurationParts{ 0, 0, 0, 500 }));
    CHECK(def.hold_duration == (DurationParts{ 0, 0, 0, 0 }));
    CHECK(def.press_amount == 10);
    CHECK(!def.infinite_pressing);

    CHECK(def.clicker_hotkey == (Hotkey{ 0, kVkF6 }));
    CHECK(def.presser_hotkey == (Hotkey{ 0, kVkF7 }));
    CHECK(!def.always_on_top);
    CHECK(!def.dark_theme);

    // Full custom round-trip
    AppSettings custom;
    custom.click_interval    = DurationParts{ 1, 2, 3, 45 };
    custom.mouse_button      = MouseButton::Right;
    custom.click_amount      = 777;
    custom.infinite_clicking = true;

    custom.target_key_vk     = 0x20; // Space
    custom.press_interval    = DurationParts{ 0, 0, 4, 250 };
    custom.hold_duration     = DurationParts{ 0, 0, 1, 750 };
    custom.press_amount      = 42;
    custom.infinite_pressing = true;

    custom.clicker_hotkey    = Hotkey{ kModCtrl | kModShift, 'K' };
    custom.presser_hotkey    = Hotkey{ kModAlt, kVkF8 };
    custom.always_on_top     = true;
    custom.dark_theme        = true;

    const std::string ini = serialize_settings(custom);
    const AppSettings parsed = parse_settings(ini);

    CHECK(parsed.click_interval    == custom.click_interval);
    CHECK(parsed.mouse_button      == MouseButton::Right);
    CHECK(parsed.click_amount      == 777);
    CHECK(parsed.infinite_clicking == true);

    CHECK(parsed.target_key_vk     == 0x20);
    CHECK(parsed.press_interval    == custom.press_interval);
    CHECK(parsed.hold_duration     == custom.hold_duration);
    CHECK(parsed.press_amount      == 42);
    CHECK(parsed.infinite_pressing == true);

    CHECK(parsed.clicker_hotkey    == custom.clicker_hotkey);
    CHECK(parsed.presser_hotkey    == custom.presser_hotkey);
    CHECK(parsed.always_on_top     == true);
    CHECK(parsed.dark_theme        == true);
}

void test_settings_sanitization_and_conflicts() {
    using namespace pilot;

    // Hotkey conflict resolution: both set to F6 -> presser resets to F7
    AppSettings c1 = default_settings();
    c1.clicker_hotkey = Hotkey{ 0, kVkF6 };
    c1.presser_hotkey = Hotkey{ 0, kVkF6 };
    sanitize_settings(c1);
    CHECK(c1.clicker_hotkey == (Hotkey{ 0, kVkF6 }));
    CHECK(c1.presser_hotkey == (Hotkey{ 0, kVkF7 }));

    // Hotkey conflict resolution: both set to F7 -> presser resets to F8
    AppSettings c2 = default_settings();
    c2.clicker_hotkey = Hotkey{ 0, kVkF7 };
    c2.presser_hotkey = Hotkey{ 0, kVkF7 };
    sanitize_settings(c2);
    CHECK(c2.clicker_hotkey == (Hotkey{ 0, kVkF7 }));
    CHECK(c2.presser_hotkey == (Hotkey{ 0, kVkF8 }));

    // Invalid values in INI fall back cleanly
    const std::string bad_ini =
        "click_hours=99999\n"
        "click_amount=0\n"
        "press_amount=5000000\n"
        "mouse_button=middle\n"
        "target_key_vk=0x1B\n"
        "clicker_hotkey_vk=0x10\n"
        "presser_hotkey_vk=0x00\n"
        "dark_theme=notabool\n";
    const AppSettings p = parse_settings(bad_ini);
    CHECK(p.click_interval.hours == kMaxHours);
    CHECK(p.click_amount == kMinAmount);
    CHECK(p.press_amount == kMaxAmount);
    CHECK(p.mouse_button == MouseButton::Left);
    CHECK(p.target_key_vk == 'E');
    CHECK(p.clicker_hotkey == (Hotkey{ 0, kVkF6 }));
    CHECK(p.presser_hotkey == (Hotkey{ 0, kVkF7 }));
    CHECK(!p.dark_theme);
}

void test_hotkeys_and_vk_names() {
    using namespace pilot;

    CHECK(vk_to_name('E') == "E");
    CHECK(vk_to_name(0x75) == "F6");
    CHECK(vk_to_name(0x76) == "F7");
    CHECK(vk_to_name(0x20) == "Space");
    CHECK(vk_to_name(0x0D) == "Enter");
    CHECK(is_extended_vk(0x26)); // Up arrow
    CHECK(!is_extended_vk('E'));
    CHECK(is_valid_target_vk('E'));
    CHECK(is_valid_target_vk(0x10)); // Shift allowed as target key
    CHECK(!is_valid_target_vk(0x1B)); // Escape disallowed
    CHECK(!is_valid_hotkey_vk(0x10)); // Modifier disallowed as standalone hotkey

    Hotkey hk{};
    CHECK(parse_hotkey("Ctrl+Shift+F6", hk));
    CHECK(hk.modifiers == (kModCtrl | kModShift));
    CHECK(hk.vk == kVkF6);
    CHECK(format_hotkey(hk) == "Ctrl+Shift+F6");

    CHECK(parse_hotkey("Alt+Space", hk));
    CHECK(hk.modifiers == kModAlt && hk.vk == 0x20);
    CHECK(!parse_hotkey("InvalidMod+F6", hk));
    CHECK(!parse_hotkey("", hk));
}


void test_lock_click_location_settings() {
    using namespace pilot;

    const AppSettings def = default_settings();
    CHECK(!def.clicker_lock_location);
    CHECK(!def.clicker_lock_has_point);
    CHECK(def.clicker_lock_x == 0);
    CHECK(def.clicker_lock_y == 0);

    AppSettings custom = default_settings();
    custom.clicker_lock_location = true;
    custom.clicker_lock_has_point = true;
    custom.clicker_lock_x = -1920;
    custom.clicker_lock_y = 420;
    const AppSettings parsed = parse_settings(serialize_settings(custom));
    CHECK(parsed.clicker_lock_location);
    CHECK(parsed.clicker_lock_has_point);
    CHECK(parsed.clicker_lock_x == -1920);
    CHECK(parsed.clicker_lock_y == 420);

    const AppSettings bad = parse_settings(
        "clicker_lock_location=true\n"
        "clicker_lock_has_point=true\n"
        "clicker_lock_x=not-a-number\n"
        "clicker_lock_y=420\n");
    CHECK(bad.clicker_lock_location);
    CHECK(!bad.clicker_lock_has_point);
    CHECK(bad.clicker_lock_x == 0);
    CHECK(bad.clicker_lock_y == 0);

    const AppSettings bad_bool = parse_settings("clicker_lock_location=maybe\n");
    CHECK(!bad_bool.clicker_lock_location);
}


void test_key_hold_enabled_settings() {
    using namespace pilot;

    const AppSettings def = default_settings();
    CHECK(!def.key_hold_enabled);

    AppSettings on = default_settings();
    on.key_hold_enabled = true;
    on.hold_duration = DurationParts{ 0, 0, 1, 250 };
    const AppSettings parsed_on = parse_settings(serialize_settings(on));
    CHECK(parsed_on.key_hold_enabled);
    CHECK(parsed_on.hold_duration == (DurationParts{ 0, 0, 1, 250 }));

    AppSettings off = default_settings();
    off.key_hold_enabled = false;
    off.hold_duration = DurationParts{ 0, 0, 2, 0 };
    const AppSettings parsed_off = parse_settings(serialize_settings(off));
    CHECK(!parsed_off.key_hold_enabled);
    CHECK(parsed_off.hold_duration == (DurationParts{ 0, 0, 2, 0 }));

    const AppSettings bad = parse_settings("key_hold_enabled=maybe\n");
    CHECK(!bad.key_hold_enabled);
}

void test_data_folder_helpers() {
    using namespace pilot;

    CHECK(parse_pointer_file_text("C:\\Users\\Vito\\Desktop\\Pilot\\\r\n") == "C:\\Users\\Vito\\Desktop\\Pilot");
    CHECK(parse_pointer_file_text("\xEF\xBB\xBF  D:\\Data\\Pilot  \nignored") == "D:\\Data\\Pilot");
    CHECK(parse_pointer_file_text("   \r\n") == "");
    CHECK(parse_pointer_file_text("C:\\") == "C:\\");

    CHECK(is_plausible_folder_path("C:\\Users\\Vito\\Desktop\\Pilot"));
    CHECK(is_plausible_folder_path("D:/Pilot"));
    CHECK(is_plausible_folder_path("\\\\Server\\Share"));
    CHECK(!is_plausible_folder_path(""));
    CHECK(!is_plausible_folder_path("relative/path"));
    CHECK(!is_plausible_folder_path("C:"));
}

} // namespace

int main() {
    test_duration_math();
    test_settings_defaults_and_roundtrip();
    test_settings_sanitization_and_conflicts();
    test_hotkeys_and_vk_names();
    test_lock_click_location_settings();
    test_key_hold_enabled_settings();
    test_data_folder_helpers();

    std::cout << "Pilot unit tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}

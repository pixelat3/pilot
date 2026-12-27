#pragma once

#include "duration.h"

#include <cstdint>
#include <string>

namespace pilot {

inline constexpr uint32_t kModAlt   = 0x0001;
inline constexpr uint32_t kModCtrl  = 0x0002;
inline constexpr uint32_t kModShift = 0x0004;
inline constexpr uint32_t kModWin   = 0x0008;

inline constexpr uint32_t kVkF6     = 0x75;
inline constexpr uint32_t kVkF7     = 0x76;
inline constexpr uint32_t kVkF8     = 0x77;

inline constexpr uint32_t kMinAmount = 1;
inline constexpr uint32_t kMaxAmount = 999999;

struct Hotkey {
    uint32_t modifiers = 0;
    uint32_t vk        = 0;

    bool operator==(const Hotkey& o) const noexcept {
        return modifiers == o.modifiers && vk == o.vk;
    }
    bool operator!=(const Hotkey& o) const noexcept { return !(*this == o); }
};

enum class MouseButton : uint32_t {
    Left  = 0,
    Right = 1
};

struct AppSettings {
    // Auto Clicker
    DurationParts click_interval{ 0, 0, 0, 100 };
    MouseButton   mouse_button      = MouseButton::Left;
    uint32_t      click_amount      = 100;
    bool          infinite_clicking = false;
    bool          clicker_lock_location = false;
    bool          clicker_lock_has_point = false;
    int           clicker_lock_x = 0;
    int           clicker_lock_y = 0;

    // Key Presser
    uint32_t      target_key_vk     = 'E';
    DurationParts press_interval{ 0, 0, 0, 500 };
    DurationParts hold_duration{ 0, 0, 0, 0 };
    bool          key_hold_enabled  = false;
    uint32_t      press_amount      = 10;
    bool          infinite_pressing = false;

    // Global Hotkeys & App Settings
    Hotkey        clicker_hotkey{ 0, kVkF6 };
    Hotkey        presser_hotkey{ 0, kVkF7 };
    bool          always_on_top     = false;
    bool          dark_theme        = false;
};

AppSettings default_settings() noexcept;
void sanitize_settings(AppSettings& s) noexcept;

std::string serialize_settings(const AppSettings& s);
AppSettings parse_settings(const std::string& ini_text);

bool is_modifier_vk(uint32_t vk) noexcept;
bool is_valid_hotkey_vk(uint32_t vk) noexcept;
bool is_valid_target_vk(uint32_t vk) noexcept;
bool is_extended_vk(uint32_t vk) noexcept;

std::string vk_to_name(uint32_t vk);
std::string format_hotkey(const Hotkey& hk);
bool parse_hotkey(const std::string& text, Hotkey& out);

} // namespace pilot

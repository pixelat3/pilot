#include "settings.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace pilot {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool parse_bool(const std::string& v, bool fallback) {
    const std::string low = to_lower(trim(v));
    if (low == "1" || low == "true" || low == "yes" || low == "on") return true;
    if (low == "0" || low == "false" || low == "no" || low == "off") return false;
    return fallback;
}

bool parse_u32(const std::string& v, uint32_t& out) {
    const std::string t = trim(v);
    if (t.empty()) return false;
    for (char c : t) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    char* end = nullptr;
    const unsigned long long val = std::strtoull(t.c_str(), &end, 10);
    if (!end || *end != '\0' || val > 0xFFFFFFFFULL) return false;
    out = static_cast<uint32_t>(val);
    return true;
}

bool parse_i32(const std::string& v, int& out) {
    const std::string t = trim(v);
    if (t.empty()) return false;
    size_t i = 0;
    if (t[0] == '-' || t[0] == '+') i = 1;
    if (i >= t.size()) return false;
    for (; i < t.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(t[i]))) return false;
    }
    char* end = nullptr;
    const long long val = std::strtoll(t.c_str(), &end, 10);
    if (!end || *end != '\0') return false;
    if (val < -2147483647LL - 1LL || val > 2147483647LL) return false;
    out = static_cast<int>(val);
    return true;
}

bool parse_vk_hex_or_dec(const std::string& v, uint32_t& out) {
    const std::string t = trim(v);
    if (t.empty()) return false;
    char* end = nullptr;
    unsigned long long val = 0;
    if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) {
        val = std::strtoull(t.c_str() + 2, &end, 16);
    } else {
        val = std::strtoull(t.c_str(), &end, 10);
    }
    if (!end || *end != '\0' || val > 0xFFULL) return false;
    out = static_cast<uint32_t>(val);
    return true;
}

} // namespace

AppSettings default_settings() noexcept {
    return AppSettings{};
}

bool is_modifier_vk(uint32_t vk) noexcept {
    return vk == 0x10 || vk == 0x11 || vk == 0x12
        || vk == 0xA0 || vk == 0xA1
        || vk == 0xA2 || vk == 0xA3
        || vk == 0xA4 || vk == 0xA5
        || vk == 0x5B || vk == 0x5C;
}

bool is_valid_hotkey_vk(uint32_t vk) noexcept {
    if (vk == 0 || vk > 0xFE) return false;
    if (is_modifier_vk(vk)) return false;
    if (vk == 0x1B) return false; // Escape reserved for cancel
    if (vk == 0x01 || vk == 0x02 || vk == 0x04 || vk == 0x05 || vk == 0x06) return false;
    return true;
}

bool is_valid_target_vk(uint32_t vk) noexcept {
    if (vk == 0 || vk > 0xFE) return false;
    // Disallow mouse buttons and Escape (used to cancel key capture)
    if (vk == 0x01 || vk == 0x02 || vk == 0x04 || vk == 0x05 || vk == 0x06) return false;
    if (vk == 0x1B) return false;
    if (vk == 0x5B || vk == 0x5C) return false; // Win keys
    return true;
}

bool is_extended_vk(uint32_t vk) noexcept {
    switch (vk) {
        case 0x21: // PageUp
        case 0x22: // PageDown
        case 0x23: // End
        case 0x24: // Home
        case 0x25: // Left
        case 0x26: // Up
        case 0x27: // Right
        case 0x28: // Down
        case 0x2C: // PrintScreen
        case 0x2D: // Insert
        case 0x2E: // Delete
        case 0x6F: // Numpad /
        case 0xA3: // RControl
        case 0xA5: // RMenu
            return true;
        default:
            return false;
    }
}

void sanitize_settings(AppSettings& s) noexcept {
    s.click_interval = clamp_duration(s.click_interval);
    s.press_interval = clamp_duration(s.press_interval);
    s.hold_duration  = clamp_duration(s.hold_duration);

    if (s.mouse_button != MouseButton::Left && s.mouse_button != MouseButton::Right) {
        s.mouse_button = MouseButton::Left;
    }
    s.click_amount = std::clamp(s.click_amount, kMinAmount, kMaxAmount);
    s.press_amount = std::clamp(s.press_amount, kMinAmount, kMaxAmount);

    if (!is_valid_target_vk(s.target_key_vk)) {
        s.target_key_vk = 'E';
    }

    s.clicker_hotkey.modifiers &= (kModAlt | kModCtrl | kModShift);
    s.presser_hotkey.modifiers &= (kModAlt | kModCtrl | kModShift);

    if (!is_valid_hotkey_vk(s.clicker_hotkey.vk)) {
        s.clicker_hotkey = Hotkey{ 0, kVkF6 };
    }
    if (!is_valid_hotkey_vk(s.presser_hotkey.vk)) {
        s.presser_hotkey = Hotkey{ 0, kVkF7 };
    }
    if (s.clicker_hotkey == s.presser_hotkey) {
        s.presser_hotkey = (s.clicker_hotkey.vk == kVkF7 && s.clicker_hotkey.modifiers == 0)
            ? Hotkey{ 0, kVkF8 }
            : Hotkey{ 0, kVkF7 };
    }
}

std::string vk_to_name(uint32_t vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x70 + 1);
    if (vk >= 0x60 && vk <= 0x69) return "Num" + std::to_string(vk - 0x60);

    switch (vk) {
        case 0x08: return "Backspace";
        case 0x09: return "Tab";
        case 0x0D: return "Enter";
        case 0x10: return "Shift";
        case 0x11: return "Ctrl";
        case 0x12: return "Alt";
        case 0x13: return "Pause";
        case 0x14: return "CapsLock";
        case 0x20: return "Space";
        case 0x21: return "PageUp";
        case 0x22: return "PageDown";
        case 0x23: return "End";
        case 0x24: return "Home";
        case 0x25: return "Left";
        case 0x26: return "Up";
        case 0x27: return "Right";
        case 0x28: return "Down";
        case 0x2C: return "PrintScreen";
        case 0x2D: return "Insert";
        case 0x2E: return "Delete";
        case 0x6A: return "Num*";
        case 0x6B: return "Num+";
        case 0x6D: return "Num-";
        case 0x6E: return "Num.";
        case 0x6F: return "Num/";
        case 0xA0: return "LShift";
        case 0xA1: return "RShift";
        case 0xA2: return "LCtrl";
        case 0xA3: return "RCtrl";
        case 0xA4: return "LAlt";
        case 0xA5: return "RAlt";
        case 0xBA: return ";";
        case 0xBB: return "=";
        case 0xBC: return ",";
        case 0xBD: return "-";
        case 0xBE: return ".";
        case 0xBF: return "/";
        case 0xC0: return "`";
        case 0xDB: return "[";
        case 0xDC: return "\\";
        case 0xDD: return "]";
        case 0xDE: return "'";
        default: {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "0x%02X", vk & 0xFFu);
            return std::string(buf);
        }
    }
}

std::string format_hotkey(const Hotkey& hk) {
    std::string out;
    if (hk.modifiers & kModCtrl)  out += "Ctrl+";
    if (hk.modifiers & kModAlt)   out += "Alt+";
    if (hk.modifiers & kModShift) out += "Shift+";
    out += vk_to_name(hk.vk);
    return out;
}

bool parse_hotkey(const std::string& text, Hotkey& out) {
    const std::string t = trim(text);
    if (t.empty()) return false;

    Hotkey hk{};
    size_t start = 0;
    std::string last_tok;
    while (start < t.size()) {
        const size_t plus = t.find('+', start);
        const std::string tok = trim(plus == std::string::npos ? t.substr(start) : t.substr(start, plus - start));
        const std::string low = to_lower(tok);
        if (plus != std::string::npos) {
            if (low == "ctrl" || low == "control") hk.modifiers |= kModCtrl;
            else if (low == "alt") hk.modifiers |= kModAlt;
            else if (low == "shift") hk.modifiers |= kModShift;
            else return false;
            start = plus + 1;
        } else {
            last_tok = tok;
            break;
        }
    }
    if (last_tok.empty()) return false;

    if (last_tok.size() == 1) {
        const unsigned char c = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(last_tok[0])));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            hk.vk = c;
            if (!is_valid_hotkey_vk(hk.vk)) return false;
            out = hk;
            return true;
        }
    }
    const std::string low = to_lower(last_tok);
    if (low.size() >= 2 && low[0] == 'f' && std::isdigit(static_cast<unsigned char>(low[1]))) {
        uint32_t fnum = 0;
        if (parse_u32(low.substr(1), fnum) && fnum >= 1 && fnum <= 24) {
            hk.vk = 0x70 + (fnum - 1);
            out = hk;
            return true;
        }
    }
    if (low.rfind("0x", 0) == 0) {
        uint32_t vk = 0;
        if (parse_vk_hex_or_dec(low, vk) && is_valid_hotkey_vk(vk)) {
            hk.vk = vk;
            out = hk;
            return true;
        }
    }
    if (low == "space") hk.vk = 0x20;
    else if (low == "enter") hk.vk = 0x0D;
    else if (low == "tab") hk.vk = 0x09;
    else if (low == "backspace") hk.vk = 0x08;
    else if (low == "insert") hk.vk = 0x2D;
    else if (low == "delete") hk.vk = 0x2E;
    else if (low == "home") hk.vk = 0x24;
    else if (low == "end") hk.vk = 0x23;
    else if (low == "pageup") hk.vk = 0x21;
    else if (low == "pagedown") hk.vk = 0x22;
    else if (low == "pause") hk.vk = 0x13;
    else if (low == "left") hk.vk = 0x25;
    else if (low == "up") hk.vk = 0x26;
    else if (low == "right") hk.vk = 0x27;
    else if (low == "down") hk.vk = 0x28;
    else return false;

    if (!is_valid_hotkey_vk(hk.vk)) return false;
    out = hk;
    return true;
}

std::string serialize_settings(const AppSettings& raw) {
    AppSettings s = raw;
    sanitize_settings(s);

    std::ostringstream os;
    os << "[AutoClicker]\n"
       << "click_hours=" << s.click_interval.hours << "\n"
       << "click_mins=" << s.click_interval.mins << "\n"
       << "click_secs=" << s.click_interval.secs << "\n"
       << "click_ms=" << s.click_interval.ms << "\n"
       << "mouse_button=" << (s.mouse_button == MouseButton::Right ? "right" : "left") << "\n"
       << "click_amount=" << s.click_amount << "\n"
       << "infinite_clicking=" << (s.infinite_clicking ? "true" : "false") << "\n"
       << "clicker_lock_location=" << (s.clicker_lock_location ? "true" : "false") << "\n"
       << "clicker_lock_has_point=" << (s.clicker_lock_has_point ? "true" : "false") << "\n"
       << "clicker_lock_x=" << s.clicker_lock_x << "\n"
       << "clicker_lock_y=" << s.clicker_lock_y << "\n"
       << "\n"
       << "[KeyPresser]\n"
       << "target_key_vk=" << s.target_key_vk << "\n"
       << "press_hours=" << s.press_interval.hours << "\n"
       << "press_mins=" << s.press_interval.mins << "\n"
       << "press_secs=" << s.press_interval.secs << "\n"
       << "press_ms=" << s.press_interval.ms << "\n"
       << "hold_hours=" << s.hold_duration.hours << "\n"
       << "hold_mins=" << s.hold_duration.mins << "\n"
       << "hold_secs=" << s.hold_duration.secs << "\n"
       << "hold_ms=" << s.hold_duration.ms << "\n"
       << "key_hold_enabled=" << (s.key_hold_enabled ? "true" : "false") << "\n"
       << "press_amount=" << s.press_amount << "\n"
       << "infinite_pressing=" << (s.infinite_pressing ? "true" : "false") << "\n"
       << "\n"
       << "[Hotkeys]\n"
       << "clicker_hotkey_vk=" << s.clicker_hotkey.vk << "\n"
       << "clicker_hotkey_mods=" << s.clicker_hotkey.modifiers << "\n"
       << "presser_hotkey_vk=" << s.presser_hotkey.vk << "\n"
       << "presser_hotkey_mods=" << s.presser_hotkey.modifiers << "\n"
       << "\n"
       << "[Appearance]\n"
       << "always_on_top=" << (s.always_on_top ? "true" : "false") << "\n"
       << "dark_theme=" << (s.dark_theme ? "true" : "false") << "\n";
    return os.str();
}

AppSettings parse_settings(const std::string& ini_text) {
    AppSettings s = default_settings();
    bool invalid_lock_coord = false;
    std::istringstream is(ini_text);
    std::string line;
    while (std::getline(is, line)) {
        const std::string t = trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#' || t[0] == '[') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = to_lower(trim(t.substr(0, eq)));
        const std::string val = trim(t.substr(eq + 1));

        uint32_t u = 0;
        if (key == "click_hours" && parse_u32(val, u)) s.click_interval.hours = u;
        else if (key == "click_mins" && parse_u32(val, u)) s.click_interval.mins = u;
        else if (key == "click_secs" && parse_u32(val, u)) s.click_interval.secs = u;
        else if (key == "click_ms" && parse_u32(val, u)) s.click_interval.ms = u;
        else if (key == "mouse_button") {
            const std::string low = to_lower(val);
            if (low == "right" || low == "1") s.mouse_button = MouseButton::Right;
            else if (low == "left" || low == "0") s.mouse_button = MouseButton::Left;
        }
        else if (key == "click_amount" && parse_u32(val, u)) s.click_amount = u;
        else if (key == "infinite_clicking") s.infinite_clicking = parse_bool(val, s.infinite_clicking);
        else if (key == "clicker_lock_location") s.clicker_lock_location = parse_bool(val, s.clicker_lock_location);
        else if (key == "clicker_lock_has_point") s.clicker_lock_has_point = parse_bool(val, s.clicker_lock_has_point);
        else if (key == "clicker_lock_x" || key == "clicker_lock_y") {
            int coord = 0;
            if (parse_i32(val, coord)) {
                if (key == "clicker_lock_x") s.clicker_lock_x = coord;
                else s.clicker_lock_y = coord;
            } else {
                invalid_lock_coord = true;
            }
        }

        else if (key == "target_key_vk" && parse_vk_hex_or_dec(val, u)) s.target_key_vk = u;
        else if (key == "press_hours" && parse_u32(val, u)) s.press_interval.hours = u;
        else if (key == "press_mins" && parse_u32(val, u)) s.press_interval.mins = u;
        else if (key == "press_secs" && parse_u32(val, u)) s.press_interval.secs = u;
        else if (key == "press_ms" && parse_u32(val, u)) s.press_interval.ms = u;
        else if (key == "hold_hours" && parse_u32(val, u)) s.hold_duration.hours = u;
        else if (key == "hold_mins" && parse_u32(val, u)) s.hold_duration.mins = u;
        else if (key == "hold_secs" && parse_u32(val, u)) s.hold_duration.secs = u;
        else if (key == "hold_ms" && parse_u32(val, u)) s.hold_duration.ms = u;
        else if (key == "key_hold_enabled") s.key_hold_enabled = parse_bool(val, s.key_hold_enabled);
        else if (key == "press_amount" && parse_u32(val, u)) s.press_amount = u;
        else if (key == "infinite_pressing") s.infinite_pressing = parse_bool(val, s.infinite_pressing);

        else if (key == "clicker_hotkey_vk" && parse_vk_hex_or_dec(val, u)) s.clicker_hotkey.vk = u;
        else if (key == "clicker_hotkey_mods" && parse_u32(val, u)) s.clicker_hotkey.modifiers = u;
        else if (key == "presser_hotkey_vk" && parse_vk_hex_or_dec(val, u)) s.presser_hotkey.vk = u;
        else if (key == "presser_hotkey_mods" && parse_u32(val, u)) s.presser_hotkey.modifiers = u;

        else if (key == "always_on_top") s.always_on_top = parse_bool(val, s.always_on_top);
        else if (key == "dark_theme") s.dark_theme = parse_bool(val, s.dark_theme);
    }

    if (invalid_lock_coord) {
        s.clicker_lock_has_point = false;
        s.clicker_lock_x = 0;
        s.clicker_lock_y = 0;
    }
    sanitize_settings(s);
    return s;
}

} // namespace pilot

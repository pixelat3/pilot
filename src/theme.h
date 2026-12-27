#pragma once

#include <cstdint>

#include <d2d1.h>
#include <dwmapi.h>
#include <windows.h>

namespace pilot {

struct ThemePalette {
    D2D1_COLOR_F windowBg;
    D2D1_COLOR_F cardBg;
    D2D1_COLOR_F cardBorder;

    D2D1_COLOR_F btnBg;
    D2D1_COLOR_F btnBorder;
    D2D1_COLOR_F btnBorderHover;
    D2D1_COLOR_F btnBorderPress;
    D2D1_COLOR_F btnText;
    D2D1_COLOR_F btnIcon;
    D2D1_COLOR_F btnDisabledText;
    D2D1_COLOR_F btnDisabledBorder;

    D2D1_COLOR_F textPrimary;
    D2D1_COLOR_F textSecondary;
    D2D1_COLOR_F textMuted;
    D2D1_COLOR_F divider;

    D2D1_COLOR_F accent;
    D2D1_COLOR_F stopRed;
    D2D1_COLOR_F activeGreen;
    D2D1_COLOR_F heartRed;
    D2D1_COLOR_F warnAmber;

    D2D1_COLOR_F toggleOffTrack;
    D2D1_COLOR_F toggleOffBorder;
    D2D1_COLOR_F toggleOnTrack;
    D2D1_COLOR_F toggleThumb;

    D2D1_COLOR_F inputBg;
    D2D1_COLOR_F inputBorder;
    D2D1_COLOR_F inputBorderFocus;
};

inline D2D1_COLOR_F rgb(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) noexcept {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

inline D2D1_COLOR_F lerp_color(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) noexcept {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    return D2D1::ColorF(
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t
    );
}

inline ThemePalette get_theme(bool dark) noexcept {
    if (!dark) {
        return ThemePalette{
            /* windowBg          */ rgb(246, 247, 249),
            /* cardBg            */ rgb(255, 255, 255),
            /* cardBorder        */ rgb(226, 230, 236),

            /* btnBg             */ rgb(255, 255, 255),
            /* btnBorder         */ rgb(218, 223, 231),
            /* btnBorderHover    */ rgb(99, 102, 241),
            /* btnBorderPress    */ rgb(67, 56, 202),
            /* btnText           */ rgb(24, 28, 36),
            /* btnIcon           */ rgb(51, 60, 77),
            /* btnDisabledText   */ rgb(160, 168, 180),
            /* btnDisabledBorder */ rgb(232, 235, 240),

            /* textPrimary       */ rgb(20, 24, 31),
            /* textSecondary     */ rgb(86, 95, 112),
            /* textMuted         */ rgb(134, 143, 158),
            /* divider           */ rgb(228, 232, 238),

            /* accent            */ rgb(79, 70, 229),
            /* stopRed           */ rgb(225, 29, 72),
            /* activeGreen       */ rgb(16, 156, 102),
            /* heartRed          */ rgb(239, 68, 68),
            /* warnAmber         */ rgb(217, 119, 6),

            /* toggleOffTrack    */ rgb(226, 230, 236),
            /* toggleOffBorder   */ rgb(203, 210, 220),
            /* toggleOnTrack     */ rgb(79, 70, 229),
            /* toggleThumb       */ rgb(255, 255, 255),

            /* inputBg           */ rgb(248, 249, 251),
            /* inputBorder       */ rgb(210, 216, 226),
            /* inputBorderFocus  */ rgb(79, 70, 229)
        };
    }

    return ThemePalette{
        /* windowBg          */ rgb(20, 22, 27),
        /* cardBg            */ rgb(28, 31, 38),
        /* cardBorder        */ rgb(46, 51, 62),

        /* btnBg             */ rgb(28, 31, 38),
        /* btnBorder         */ rgb(52, 58, 70),
        /* btnBorderHover    */ rgb(129, 140, 248),
        /* btnBorderPress    */ rgb(165, 180, 252),
        /* btnText           */ rgb(238, 241, 247),
        /* btnIcon           */ rgb(203, 211, 224),
        /* btnDisabledText   */ rgb(94, 102, 118),
        /* btnDisabledBorder */ rgb(38, 42, 52),

        /* textPrimary       */ rgb(241, 244, 249),
        /* textSecondary     */ rgb(156, 165, 182),
        /* textMuted         */ rgb(110, 119, 136),
        /* divider           */ rgb(42, 47, 58),

        /* accent            */ rgb(129, 140, 248),
        /* stopRed           */ rgb(251, 113, 133),
        /* activeGreen       */ rgb(52, 211, 153),
        /* heartRed          */ rgb(248, 113, 113),
        /* warnAmber         */ rgb(251, 191, 36),

        /* toggleOffTrack    */ rgb(45, 50, 62),
        /* toggleOffBorder   */ rgb(64, 71, 86),
        /* toggleOnTrack     */ rgb(99, 102, 241),
        /* toggleThumb       */ rgb(248, 250, 252),

        /* inputBg           */ rgb(22, 25, 31),
        /* inputBorder       */ rgb(56, 63, 77),
        /* inputBorderFocus  */ rgb(129, 140, 248)
    };
}

inline void apply_dwm_dark_titlebar(HWND hwnd, bool dark) noexcept {
    if (!hwnd) return;
    const BOOL val = dark ? TRUE : FALSE;
    const DWORD attr20 = 20;
    const DWORD attr19 = 19;
    if (FAILED(DwmSetWindowAttribute(hwnd, attr20, &val, sizeof(val)))) {
        DwmSetWindowAttribute(hwnd, attr19, &val, sizeof(val));
    }
}

} // namespace pilot

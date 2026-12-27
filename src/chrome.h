#pragma once

#include "theme.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <dwmapi.h>
#include <uxtheme.h>
#include <windows.h>
#include <windowsx.h>

namespace pilot {

constexpr float kTitleBarH = 36.0f;
constexpr float kCaptionBtnW = 42.0f;

enum class CaptionBtn {
    None,
    Minimize,
    Close
};

constexpr DWORD kCustomFrameStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

inline void apply_custom_frame(HWND hwnd, bool dark) noexcept {
    if (!hwnd) return;
    apply_dwm_dark_titlebar(hwnd, dark);

    const DWORD pref = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));

    const MARGINS margins{ 0, 0, 0, 1 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

inline void size_client_to_logical(HWND hwnd, float logicalW, float logicalH, UINT dpi, bool center) noexcept {
    if (!hwnd || dpi == 0) return;
    const float scale = static_cast<float>(dpi) / 96.0f;
    const int wantW = static_cast<int>(std::lround(logicalW * scale));
    const int wantH = static_cast<int>(std::lround(logicalH * scale));

    RECT client{};
    RECT window{};
    GetClientRect(hwnd, &client);
    GetWindowRect(hwnd, &window);
    const int extraW = (window.right - window.left) - (client.right - client.left);
    const int extraH = (window.bottom - window.top) - (client.bottom - client.top);
    const int winW = wantW + std::max(0, extraW);
    const int winH = wantH + std::max(0, extraH);

    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED;
    int x = window.left;
    int y = window.top;
    if (center) {
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2;
            y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2;
        }
    } else {
        flags |= SWP_NOMOVE;
    }
    SetWindowPos(hwnd, nullptr, x, y, winW, winH, flags);
}

inline D2D1_RECT_F caption_close_rect(float logicalW) noexcept {
    return D2D1::RectF(logicalW - kCaptionBtnW, 0.0f, logicalW, kTitleBarH);
}

inline D2D1_RECT_F caption_min_rect(float logicalW) noexcept {
    return D2D1::RectF(logicalW - kCaptionBtnW * 2.0f, 0.0f, logicalW - kCaptionBtnW, kTitleBarH);
}

inline bool dip_in_rect(const D2D1_RECT_F& r, float x, float y) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

inline CaptionBtn hit_caption_button(float x, float y, float logicalW, bool has_minimize) noexcept {
    if (dip_in_rect(caption_close_rect(logicalW), x, y)) return CaptionBtn::Close;
    if (has_minimize && dip_in_rect(caption_min_rect(logicalW), x, y)) return CaptionBtn::Minimize;
    return CaptionBtn::None;
}

inline LRESULT custom_frame_nccalcsize(HWND hwnd, WPARAM wParam, LPARAM lParam) noexcept {
    if (wParam == TRUE && IsZoomed(hwnd)) {
        auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
        const UINT dpi = GetDpiForWindow(hwnd);
        const int frameX = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        const int frameY = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        params->rgrc[0].left += frameX;
        params->rgrc[0].right -= frameX;
        params->rgrc[0].top += frameY;
        params->rgrc[0].bottom -= frameY;
    }
    return 0;
}

inline LRESULT custom_frame_nchittest(HWND hwnd, LPARAM lParam, UINT dpi,
                                      float logicalW, bool has_minimize) noexcept {
    POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    ScreenToClient(hwnd, &pt);
    const float scale = static_cast<float>(dpi ? dpi : 96) / 96.0f;
    const float x = static_cast<float>(pt.x) / scale;
    const float y = static_cast<float>(pt.y) / scale;
    if (y >= 0.0f && y < kTitleBarH) {
        if (hit_caption_button(x, y, logicalW, has_minimize) != CaptionBtn::None) {
            return HTCLIENT;
        }
        return HTCAPTION;
    }
    return HTCLIENT;
}

inline void draw_window_border(ID2D1HwndRenderTarget* rt, ID2D1SolidColorBrush* brush,
                               float logicalW, float logicalH, const ThemePalette& th) {
    brush->SetColor(th.cardBorder);
    rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, logicalW - 0.5f, logicalH - 0.5f), brush, 1.0f);
}

inline void draw_custom_titlebar(ID2D1HwndRenderTarget* rt,
                                 ID2D1SolidColorBrush* brush,
                                 IDWriteTextFormat* titleFmt,
                                 float logicalW,
                                 const wchar_t* title,
                                 bool has_minimize,
                                 CaptionBtn hover,
                                 CaptionBtn press,
                                 const ThemePalette& th,
                                 bool dark) {
    brush->SetColor(th.textPrimary);
    const D2D1_RECT_F titleRc = D2D1::RectF(
        14.0f, 0.0f,
        logicalW - (has_minimize ? kCaptionBtnW * 2.0f : kCaptionBtnW) - 8.0f,
        kTitleBarH);
    rt->DrawTextW(title, static_cast<UINT32>(wcslen(title)), titleFmt, titleRc, brush);

    auto paint_btn = [&](const D2D1_RECT_F& r, CaptionBtn id, bool is_close) {
        const bool hovered = hover == id;
        const bool pressed = press == id;
        if (hovered || pressed) {
            D2D1_COLOR_F fill;
            if (is_close) {
                fill = pressed ? rgb(185, 28, 48) : rgb(220, 38, 58);
                if (!dark && !pressed) fill = rgb(232, 17, 35);
            } else {
                fill = dark ? rgb(48, 53, 64) : rgb(228, 232, 238);
                if (pressed) fill = dark ? rgb(62, 68, 82) : rgb(214, 219, 228);
            }
            const D2D1_RECT_F inset = D2D1::RectF(r.left + 4.0f, r.top + 5.0f, r.right - 4.0f, r.bottom - 5.0f);
            brush->SetColor(fill);
            rt->FillRoundedRectangle(D2D1::RoundedRect(inset, 6.0f, 6.0f), brush);
        }

        const float cx = (r.left + r.right) * 0.5f;
        const float cy = (r.top + r.bottom) * 0.5f;
        const bool lightGlyph = is_close && (hovered || pressed);
        brush->SetColor(lightGlyph ? rgb(255, 255, 255) : th.textSecondary);
        if (is_close) {
            const float s = 4.6f;
            rt->DrawLine(D2D1::Point2F(cx - s, cy - s), D2D1::Point2F(cx + s, cy + s), brush, 1.35f);
            rt->DrawLine(D2D1::Point2F(cx + s, cy - s), D2D1::Point2F(cx - s, cy + s), brush, 1.35f);
        } else {
            rt->DrawLine(D2D1::Point2F(cx - 5.5f, cy), D2D1::Point2F(cx + 5.5f, cy), brush, 1.35f);
        }
    };

    if (has_minimize) paint_btn(caption_min_rect(logicalW), CaptionBtn::Minimize, false);
    paint_btn(caption_close_rect(logicalW), CaptionBtn::Close, true);

    brush->SetColor(th.divider);
    rt->DrawLine(D2D1::Point2F(0.0f, kTitleBarH - 0.5f), D2D1::Point2F(logicalW, kTitleBarH - 0.5f), brush, 1.0f);
}

} // namespace pilot

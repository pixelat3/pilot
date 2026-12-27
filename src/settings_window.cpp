#include "settings_window.h"
#include "data_folder.h"
#include "settings_win.h"
#include "version.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <shellapi.h>
#include <windowsx.h>

namespace pilot {

namespace {

constexpr const wchar_t* kSettingsClassName = L"PilotSettingsWindowClass";

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

template <typename T>
void safe_release(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

bool pt_in_rect(const D2D1_RECT_F& r, float x, float y) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

} // namespace

SettingsWindow::SettingsWindow(ID2D1Factory* d2d_factory, IDWriteFactory* dwrite_factory)
    : d2d_factory_(d2d_factory), dwrite_factory_(dwrite_factory) {
    create_text_formats();
}

SettingsWindow::~SettingsWindow() {
    close();
    discard_device_resources();
    discard_text_formats();
}

void SettingsWindow::create_text_formats() {
    if (!dwrite_factory_) return;

    auto make = [&](float size, DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT halign, IDWriteTextFormat** out) {
        if (SUCCEEDED(dwrite_factory_->CreateTextFormat(
                L"Segoe UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                size, L"en-us", out))) {
            (*out)->SetTextAlignment(halign);
            (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    };

    make(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_titlebar_);
    make(10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_section_);
    make(12.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_label_);
    make(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_btn_);
    make(11.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_version_);
    make(10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, &fmt_notice_);

    if (SUCCEEDED(dwrite_factory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 11.0f, L"en-us", &fmt_tip_))) {
        fmt_tip_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        fmt_tip_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        fmt_tip_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }
}

void SettingsWindow::discard_text_formats() {
    safe_release(fmt_titlebar_);
    safe_release(fmt_section_);
    safe_release(fmt_label_);
    safe_release(fmt_btn_);
    safe_release(fmt_version_);
    safe_release(fmt_notice_);
    safe_release(fmt_tip_);
}

void SettingsWindow::create_device_resources() {
    if (rt_ || !hwnd_ || !d2d_factory_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const D2D1_SIZE_U sz = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = static_cast<float>(dpi_);
    props.dpiY = static_cast<float>(dpi_);
    if (SUCCEEDED(d2d_factory_->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd_, sz), &rt_))) {
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        rt_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &brush_);
    }
}

void SettingsWindow::discard_device_resources() {
    safe_release(brush_);
    safe_release(rt_);
}

void SettingsWindow::show(HWND owner, const AppSettings& current_settings, Callbacks callbacks) {
    settings_ = current_settings;
    callbacks_ = std::move(callbacks);
    anim_topmost_ = settings_.always_on_top ? 1.0f : 0.0f;
    anim_dark_ = settings_.dark_theme ? 1.0f : 0.0f;
    capturing_hotkey_ = 0;
    notice_text_.clear();
    notice_is_error_ = false;
    hover_id_ = HitId::None;
    press_id_ = HitId::None;
    hover_caption_ = CaptionBtn::None;
    press_caption_ = CaptionBtn::None;

    if (is_open()) {
        apply_custom_frame(hwnd_, settings_.dark_theme);
        SetForegroundWindow(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = SettingsWindow::wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.lpszClassName = kSettingsClassName;
    RegisterClassExW(&wc);

    dpi_ = owner ? GetDpiForWindow(owner) : 96;
    if (dpi_ == 0) dpi_ = 96;
    const float scale = static_cast<float>(dpi_) / 96.0f;
    const int winW = static_cast<int>(std::lround(kLogicalW * scale));
    const int winH = static_cast<int>(std::lround(kLogicalH * scale));

    int posX = CW_USEDEFAULT;
    int posY = CW_USEDEFAULT;
    if (owner) {
        RECT orc{};
        GetWindowRect(owner, &orc);
        posX = orc.left + ((orc.right - orc.left) - winW) / 2;
        posY = orc.top + ((orc.bottom - orc.top) - winH) / 2;
        if (posY < 20) posY = 20;
    }

    hwnd_ = CreateWindowExW(
        0, kSettingsClassName, L"Settings",
        kCustomFrameStyle, posX, posY, winW, winH,
        owner, nullptr, hInst, this);
    if (!hwnd_) return;

    apply_custom_frame(hwnd_, settings_.dark_theme);
    size_client_to_logical(hwnd_, kLogicalW, kLogicalH, dpi_, false);
    if (settings_.always_on_top) {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
}

void SettingsWindow::close() {
    if (capturing_hotkey_ != 0) {
        capturing_hotkey_ = 0;
        if (callbacks_.on_hotkey_capture_state) callbacks_.on_hotkey_capture_state(false);
    }
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void SettingsWindow::sync_settings(const AppSettings& settings) {
    settings_ = settings;
    if (is_open()) {
        apply_custom_frame(hwnd_, settings_.dark_theme);
        start_anim_timer();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

SettingsWindow::Layout SettingsWindow::compute_layout() const noexcept {
    Layout L{};
    const float pad = 14.0f;
    const float cardL = pad;
    const float cardR = kLogicalW - pad;
    const float innerL = cardL + 12.0f;
    const float innerR = cardR - 12.0f;
    const float gap = 10.0f;

    // 1. HOTKEYS card (y = 48..148, h = 100)
    float y = kTitleBarH + 12.0f;
    L.cardHotkeys = D2D1::RectF(cardL, y, cardR, y + 100.0f);
    const float hkBtnW = 104.0f;
    const float hkRow1 = y + 24.0f;
    L.clickerLabel     = D2D1::RectF(innerL, hkRow1, innerR - hkBtnW - 8.0f, hkRow1 + 28.0f);
    L.clickerHotkeyBtn = D2D1::RectF(innerR - hkBtnW, hkRow1, innerR, hkRow1 + 28.0f);
    const float hkRow2 = hkRow1 + 28.0f + 10.0f;
    L.presserLabel     = D2D1::RectF(innerL, hkRow2, innerR - hkBtnW - 8.0f, hkRow2 + 28.0f);
    L.presserHotkeyBtn = D2D1::RectF(innerR - hkBtnW, hkRow2, innerR, hkRow2 + 28.0f);

    // 2. APPEARANCE card (y = 158..254, h = 96)
    y = L.cardHotkeys.bottom + gap;
    L.cardAppearance = D2D1::RectF(cardL, y, cardR, y + 96.0f);
    const float togW = 42.0f;
    const float togH = 22.0f;
    const float apRow1 = y + 24.0f;
    L.alwaysOnTopLabel  = D2D1::RectF(innerL, apRow1, innerR - togW - 10.0f, apRow1 + 26.0f);
    L.toggleAlwaysOnTop = D2D1::RectF(innerR - togW, apRow1 + 2.0f, innerR, apRow1 + 2.0f + togH);
    const float apRow2 = apRow1 + 26.0f + 10.0f;
    L.darkLabel         = D2D1::RectF(innerL, apRow2, innerR - togW - 10.0f, apRow2 + 26.0f);
    L.toggleDarkTheme   = D2D1::RectF(innerR - togW, apRow2 + 2.0f, innerR, apRow2 + 2.0f + togH);

    // 3. Unlabeled Data Folder card (y = 264..312, h = 48)
    y = L.cardAppearance.bottom + gap;
    L.cardData = D2D1::RectF(cardL, y, cardR, y + 48.0f);
    const float dataBtnW = 92.0f;
    const float dataRowY = y + 10.0f;
    L.dataLabel     = D2D1::RectF(innerL, dataRowY, innerR - dataBtnW - 8.0f, dataRowY + 28.0f);
    L.changeDataBtn = D2D1::RectF(innerR - dataBtnW, dataRowY, innerR, dataRowY + 28.0f);

    // 4. Centered Version Button: strictly 14 DIPs above (312 -> 326) and 14 DIPs below (354 -> 368)
    const float verW = 116.0f;
    const float verH = 28.0f;
    const float verY = L.cardData.bottom + 14.0f;
    const float verL = (kLogicalW - verW) * 0.5f;
    L.versionBtn = D2D1::RectF(verL, verY, verL + verW, verY + verH);

    return L;
}

SettingsWindow::HitId SettingsWindow::hit_test(float x, float y) const noexcept {
    const Layout L = compute_layout();
    if (pt_in_rect(L.clickerHotkeyBtn, x, y))  return HitId::ClickerHotkeyBtn;
    if (pt_in_rect(L.presserHotkeyBtn, x, y))  return HitId::PresserHotkeyBtn;
    if (pt_in_rect(L.toggleAlwaysOnTop, x, y)) return HitId::ToggleAlwaysOnTop;
    if (pt_in_rect(L.toggleDarkTheme, x, y))   return HitId::ToggleDarkTheme;
    if (pt_in_rect(L.changeDataBtn, x, y))     return HitId::ChangeDataFolder;
    if (pt_in_rect(L.versionBtn, x, y))        return HitId::VersionLink;
    return HitId::None;
}

void SettingsWindow::draw_card(const D2D1_RECT_F& r, const wchar_t* title, const ThemePalette& th) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 10.0f, 10.0f);
    brush_->SetColor(th.cardBg);
    rt_->FillRoundedRectangle(rr, brush_);
    brush_->SetColor(th.cardBorder);
    rt_->DrawRoundedRectangle(rr, brush_, 1.0f);

    if (title && title[0]) {
        brush_->SetColor(th.textMuted);
        const D2D1_RECT_F tr = D2D1::RectF(r.left + 12.0f, r.top + 4.0f, r.right - 12.0f, r.top + 22.0f);
        rt_->DrawTextW(title, static_cast<UINT32>(wcslen(title)), fmt_section_, tr, brush_);
    }
}

void SettingsWindow::draw_outline_button(const D2D1_RECT_F& r, const std::wstring& text,
                                         bool hovered, bool pressed, bool active,
                                         const ThemePalette& th, float radius) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
    brush_->SetColor(th.inputBg);
    rt_->FillRoundedRectangle(rr, brush_);

    D2D1_COLOR_F borderCol = th.btnBorder;
    float strokeW = 1.15f;
    if (active) {
        borderCol = th.accent;
        strokeW = 1.85f;
    } else if (pressed) {
        borderCol = th.btnBorderPress;
        strokeW = 1.85f;
    } else if (hovered) {
        borderCol = th.btnBorderHover;
        strokeW = 1.6f;
    }

    brush_->SetColor(borderCol);
    rt_->DrawRoundedRectangle(rr, brush_, strokeW);

    brush_->SetColor(active ? th.accent : th.textPrimary);
    rt_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt_btn_, r, brush_);
}

void SettingsWindow::draw_toggle(const D2D1_RECT_F& r, float anim_t, bool hovered, const ThemePalette& th) {
    const float h = r.bottom - r.top;
    const float radius = h * 0.5f;
    const D2D1_ROUNDED_RECT track = D2D1::RoundedRect(r, radius, radius);

    brush_->SetColor(lerp_color(th.toggleOffTrack, th.toggleOnTrack, anim_t));
    rt_->FillRoundedRectangle(track, brush_);

    brush_->SetColor(hovered ? th.btnBorderHover : lerp_color(th.toggleOffBorder, th.toggleOnTrack, anim_t));
    rt_->DrawRoundedRectangle(track, brush_, hovered ? 1.5f : 1.0f);

    const float pad = 3.0f;
    const float thumbR = radius - pad;
    const float cx = (r.left + radius) + anim_t * ((r.right - radius) - (r.left + radius));
    const float cy = (r.top + r.bottom) * 0.5f;
    brush_->SetColor(th.toggleThumb);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), thumbR, thumbR), brush_);
}

void SettingsWindow::draw_path_tooltip(const D2D1_RECT_F& anchor, const ThemePalette& th) {
    const std::wstring path = get_data_folder();
    if (path.empty() || !dwrite_factory_ || !fmt_tip_) return;

    const float maxW = kLogicalW - 36.0f;
    const float padX = 9.0f;
    const float padY = 6.0f;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dwrite_factory_->CreateTextLayout(
            path.c_str(), static_cast<UINT32>(path.size()), fmt_tip_, maxW - padX * 2.0f, 80.0f, &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);
    const float boxW = std::min(maxW, tm.width + padX * 2.0f + 2.0f);
    const float boxH = tm.height + padY * 2.0f;
    float left = anchor.right - boxW;
    if (left < 14.0f) left = 14.0f;
    const float top = anchor.top - boxH - 6.0f;

    const D2D1_RECT_F rc = D2D1::RectF(left, top, left + boxW, top + boxH);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, 7.0f, 7.0f);
    brush_->SetColor(settings_.dark_theme ? rgb(36, 40, 50, 0.98f) : rgb(24, 28, 36, 0.95f));
    rt_->FillRoundedRectangle(rr, brush_);
    brush_->SetColor(th.cardBorder);
    rt_->DrawRoundedRectangle(rr, brush_, 1.0f);
    brush_->SetColor(rgb(244, 246, 250));
    rt_->DrawTextLayout(D2D1::Point2F(left + padX, top + padY), layout, brush_);
    layout->Release();
}

void SettingsWindow::render() {
    create_device_resources();
    if (!rt_ || !brush_) return;

    const ThemePalette th = get_theme(settings_.dark_theme);
    const Layout L = compute_layout();

    rt_->BeginDraw();
    rt_->Clear(th.windowBg);

    draw_custom_titlebar(rt_, brush_, fmt_titlebar_, kLogicalW, L"Settings",
                         false, hover_caption_, press_caption_, th, settings_.dark_theme);

    // 1. HOTKEYS
    draw_card(L.cardHotkeys, L"HOTKEYS", th);
    if (!notice_text_.empty()) {
        brush_->SetColor(notice_is_error_ ? th.stopRed : th.activeGreen);
        const D2D1_RECT_F nr = D2D1::RectF(L.cardHotkeys.left + 84.0f, L.cardHotkeys.top + 4.0f,
                                           L.cardHotkeys.right - 12.0f, L.cardHotkeys.top + 22.0f);
        rt_->DrawTextW(notice_text_.c_str(), static_cast<UINT32>(notice_text_.size()), fmt_notice_, nr, brush_);
    }

    brush_->SetColor(th.textPrimary);
    rt_->DrawTextW(L"Clicker Hotkey", 14, fmt_label_, L.clickerLabel, brush_);
    const std::wstring clickerHkTxt = (capturing_hotkey_ == 1)
        ? L"Press key..." : utf8_to_wide(format_hotkey(settings_.clicker_hotkey));
    draw_outline_button(L.clickerHotkeyBtn, clickerHkTxt,
                        hover_id_ == HitId::ClickerHotkeyBtn, press_id_ == HitId::ClickerHotkeyBtn,
                        capturing_hotkey_ == 1, th);

    brush_->SetColor(th.textPrimary);
    rt_->DrawTextW(L"Key Presser Hotkey", 18, fmt_label_, L.presserLabel, brush_);
    const std::wstring presserHkTxt = (capturing_hotkey_ == 2)
        ? L"Press key..." : utf8_to_wide(format_hotkey(settings_.presser_hotkey));
    draw_outline_button(L.presserHotkeyBtn, presserHkTxt,
                        hover_id_ == HitId::PresserHotkeyBtn, press_id_ == HitId::PresserHotkeyBtn,
                        capturing_hotkey_ == 2, th);

    // 2. APPEARANCE
    draw_card(L.cardAppearance, L"APPEARANCE", th);
    brush_->SetColor(th.textPrimary);
    rt_->DrawTextW(L"Always on Top", 13, fmt_label_, L.alwaysOnTopLabel, brush_);
    draw_toggle(L.toggleAlwaysOnTop, anim_topmost_, hover_id_ == HitId::ToggleAlwaysOnTop, th);

    brush_->SetColor(th.textPrimary);
    rt_->DrawTextW(L"Dark Theme", 10, fmt_label_, L.darkLabel, brush_);
    draw_toggle(L.toggleDarkTheme, anim_dark_, hover_id_ == HitId::ToggleDarkTheme, th);

    // 3. Unlabeled Data Folder card
    draw_card(L.cardData, nullptr, th);
    brush_->SetColor(th.textPrimary);
    rt_->DrawTextW(L"Data Folder", 11, fmt_label_, L.dataLabel, brush_);
    draw_outline_button(L.changeDataBtn, L"Change...",
                        hover_id_ == HitId::ChangeDataFolder, press_id_ == HitId::ChangeDataFolder,
                        false, th);

    // 4. Version link button
    {
        const bool hov = hover_id_ == HitId::VersionLink;
        const bool prs = press_id_ == HitId::VersionLink;
        const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(L.versionBtn, 7.0f, 7.0f);
        brush_->SetColor(th.cardBg);
        rt_->FillRoundedRectangle(rr, brush_);
        brush_->SetColor(prs ? th.btnBorderPress : (hov ? th.btnBorderHover : th.cardBorder));
        rt_->DrawRoundedRectangle(rr, brush_, (hov || prs) ? 1.5f : 1.0f);
        brush_->SetColor((hov || prs) ? th.accent : th.textSecondary);
        rt_->DrawTextW(kVersionLabel, static_cast<UINT32>(wcslen(kVersionLabel)), fmt_version_, L.versionBtn, brush_);
    }

    if (hover_id_ == HitId::ChangeDataFolder) {
        draw_path_tooltip(L.changeDataBtn, th);
    }

    draw_window_border(rt_, brush_, kLogicalW, kLogicalH, th);

    const HRESULT hr = rt_->EndDraw();
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
        discard_device_resources();
    }
}

void SettingsWindow::commit_settings(bool rebind_hotkeys) {
    sanitize_settings(settings_);
    if (rebind_hotkeys && callbacks_.on_rebind_hotkeys) {
        const std::string err = callbacks_.on_rebind_hotkeys(settings_);
        if (!err.empty()) {
            notice_text_ = L"Hotkey in use";
            notice_is_error_ = true;
        } else {
            notice_text_.clear();
            notice_is_error_ = false;
        }
    }
    if (callbacks_.on_settings_changed) {
        callbacks_.on_settings_changed(settings_);
    }
    start_anim_timer();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::start_anim_timer() {
    if (hwnd_ && !anim_timer_on_) {
        SetTimer(hwnd_, kAnimTimerId, 16, nullptr);
        anim_timer_on_ = true;
    }
}

void SettingsWindow::step_animations() {
    auto step = [](float& cur, float target) -> bool {
        const float d = target - cur;
        if (std::fabs(d) < 0.01f) {
            cur = target;
            return false;
        }
        cur += d * 0.28f;
        return true;
    };

    bool busy = false;
    busy |= step(anim_topmost_, settings_.always_on_top ? 1.0f : 0.0f);
    busy |= step(anim_dark_, settings_.dark_theme ? 1.0f : 0.0f);

    if (!busy && anim_timer_on_) {
        KillTimer(hwnd_, kAnimTimerId);
        anim_timer_on_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::handle_hotkey_capture(WPARAM vk) {
    const uint32_t key = static_cast<uint32_t>(vk);
    if (key == VK_ESCAPE) {
        capturing_hotkey_ = 0;
        notice_text_.clear();
        if (callbacks_.on_hotkey_capture_state) callbacks_.on_hotkey_capture_state(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (is_modifier_vk(key)) return;
    if (!is_valid_hotkey_vk(key)) return;

    uint32_t mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= kModCtrl;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= kModAlt;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= kModShift;

    const Hotkey candidate{ mods, key };
    const Hotkey other = (capturing_hotkey_ == 1) ? settings_.presser_hotkey : settings_.clicker_hotkey;
    if (candidate == other) {
        notice_text_ = L"Already used";
        notice_is_error_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (capturing_hotkey_ == 1) settings_.clicker_hotkey = candidate;
    else if (capturing_hotkey_ == 2) settings_.presser_hotkey = candidate;

    capturing_hotkey_ = 0;
    notice_text_.clear();
    notice_is_error_ = false;
    if (callbacks_.on_hotkey_capture_state) callbacks_.on_hotkey_capture_state(false);
    commit_settings(true);
}

LRESULT CALLBACK SettingsWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handle_message(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    const float scale = static_cast<float>(dpi_ ? dpi_ : 96) / 96.0f;

    switch (msg) {
        case WM_NCCALCSIZE:
            return custom_frame_nccalcsize(hwnd_, wParam, lParam);

        case WM_NCHITTEST:
            return custom_frame_nchittest(hwnd_, lParam, dpi_, kLogicalW, false);

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            render();
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_SIZE:
            if (rt_) {
                const UINT32 w = std::max<UINT32>(1, LOWORD(lParam));
                const UINT32 h = std::max<UINT32>(1, HIWORD(lParam));
                rt_->Resize(D2D1::SizeU(w, h));
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_DPICHANGED: {
            dpi_ = HIWORD(wParam);
            if (rt_) rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            size_client_to_logical(hwnd_, kLogicalW, kLogicalH, dpi_, false);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (!mouse_tracked_) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
                TrackMouseEvent(&tme);
                mouse_tracked_ = true;
            }
            const float x = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
            const float y = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;
            const CaptionBtn cap = hit_caption_button(x, y, kLogicalW, false);
            const HitId hit = (cap == CaptionBtn::None) ? hit_test(x, y) : HitId::None;
            if (cap != hover_caption_ || hit != hover_id_) {
                hover_caption_ = cap;
                hover_id_ = hit;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracked_ = false;
            if (hover_caption_ != CaptionBtn::None || hover_id_ != HitId::None) {
                hover_caption_ = CaptionBtn::None;
                hover_id_ = HitId::None;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                const bool hand = (hover_id_ != HitId::None) || (hover_caption_ != CaptionBtn::None);
                SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd_);
            const float x = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
            const float y = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;
            const CaptionBtn cap = hit_caption_button(x, y, kLogicalW, false);
            if (cap != CaptionBtn::None) {
                press_caption_ = cap;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            press_id_ = hit_test(x, y);
            if (press_id_ != HitId::None) SetCapture(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_LBUTTONUP: {
            if (GetCapture() == hwnd_) ReleaseCapture();
            const float x = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
            const float y = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;

            if (press_caption_ != CaptionBtn::None) {
                const CaptionBtn cap = hit_caption_button(x, y, kLogicalW, false);
                const CaptionBtn was = press_caption_;
                press_caption_ = CaptionBtn::None;
                if (cap == was && cap == CaptionBtn::Close) {
                    close();
                    return 0;
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            const HitId hit = hit_test(x, y);
            const HitId was = press_id_;
            press_id_ = HitId::None;

            if (hit == was && hit != HitId::None) {
                switch (hit) {
                    case HitId::ClickerHotkeyBtn:
                        capturing_hotkey_ = (capturing_hotkey_ == 1) ? 0 : 1;
                        notice_text_.clear();
                        if (callbacks_.on_hotkey_capture_state) callbacks_.on_hotkey_capture_state(capturing_hotkey_ != 0);
                        break;
                    case HitId::PresserHotkeyBtn:
                        capturing_hotkey_ = (capturing_hotkey_ == 2) ? 0 : 2;
                        notice_text_.clear();
                        if (callbacks_.on_hotkey_capture_state) callbacks_.on_hotkey_capture_state(capturing_hotkey_ != 0);
                        break;
                    case HitId::ToggleAlwaysOnTop:
                        settings_.always_on_top = !settings_.always_on_top;
                        commit_settings(false);
                        break;
                    case HitId::ToggleDarkTheme:
                        settings_.dark_theme = !settings_.dark_theme;
                        apply_custom_frame(hwnd_, settings_.dark_theme);
                        commit_settings(false);
                        break;
                    case HitId::ChangeDataFolder: {
                        if (callbacks_.on_modal_dialog) callbacks_.on_modal_dialog(true);
                        std::wstring chosen;
                        const bool picked = pick_data_folder(hwnd_, chosen);
                        if (callbacks_.on_modal_dialog) callbacks_.on_modal_dialog(false);
                        if (picked && set_data_folder(chosen)) {
                            save_settings_to_disk(settings_);
                        }
                        break;
                    }
                    case HitId::VersionLink:
                        ShellExecuteW(nullptr, L"open", kReleaseUrlWide, nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                    default:
                        break;
                }
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (capturing_hotkey_ != 0) {
                handle_hotkey_capture(wParam);
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                close();
                return 0;
            }
            break;

        case WM_TIMER:
            if (wParam == kAnimTimerId) {
                step_animations();
                return 0;
            }
            break;

        case WM_DESTROY: {
            if (anim_timer_on_) {
                KillTimer(hwnd_, kAnimTimerId);
                anim_timer_on_ = false;
            }
            if (capturing_hotkey_ != 0) {
                capturing_hotkey_ = 0;
                if (callbacks_.on_hotkey_capture_state) callbacks_.on_hotkey_capture_state(false);
            }
            discard_device_resources();
            hwnd_ = nullptr;
            if (callbacks_.on_closed) callbacks_.on_closed();
            return 0;
        }

        default:
            break;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace pilot

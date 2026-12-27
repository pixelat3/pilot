#include "main_window.h"
#include "logger.h"
#include "settings_win.h"
#include "version.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <windowsx.h>

namespace pilot {

namespace {

constexpr const wchar_t* kMainClassName = L"PilotMainWindowClass";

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

UINT to_win32_mods(uint32_t mods) noexcept {
    UINT out = MOD_NOREPEAT;
    if (mods & kModAlt)   out |= MOD_ALT;
    if (mods & kModCtrl)  out |= MOD_CONTROL;
    if (mods & kModShift) out |= MOD_SHIFT;
    return out;
}

float measure_text(IDWriteFactory* dw, IDWriteTextFormat* fmt, const std::wstring& txt, float maxW, float maxH) {
    if (!dw || !fmt || txt.empty()) return 0.0f;
    IDWriteTextLayout* layout = nullptr;
    float w = 0.0f;
    if (SUCCEEDED(dw->CreateTextLayout(txt.c_str(), static_cast<UINT32>(txt.size()), fmt, maxW, maxH, &layout))) {
        DWRITE_TEXT_METRICS tm{};
        layout->GetMetrics(&tm);
        w = tm.width;
        layout->Release();
    }
    return w;
}

} // namespace

MainWindow::MainWindow(ID2D1Factory* d2d_factory, IDWriteFactory* dwrite_factory, const AppSettings& initial_settings)
    : d2d_factory_(d2d_factory),
      dwrite_factory_(dwrite_factory),
      settings_(initial_settings),
      settings_wnd_(std::make_unique<SettingsWindow>(d2d_factory, dwrite_factory)) {
    sanitize_settings(settings_);
    anim_inf_click_ = settings_.infinite_clicking ? 1.0f : 0.0f;
    anim_inf_press_ = settings_.infinite_pressing ? 1.0f : 0.0f;
    anim_hold_enabled_ = settings_.key_hold_enabled ? 1.0f : 0.0f;
    anim_lock_ = settings_.clicker_lock_location ? 1.0f : 0.0f;
    create_text_formats();
}

MainWindow::~MainWindow() {
    unhook_pick_hooks();
    clicker_.stop();
    presser_.stop();
    if (settings_wnd_) settings_wnd_->close();
    unregister_hotkeys();
    discard_device_resources();
    discard_text_formats();
}

void MainWindow::create_text_formats() {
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
    make(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_tab_);
    make(10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_section_);
    make(12.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_label_);
    make(10.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_mini_);
    make(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_input_);
    make(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_btn_);
    make(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_action_);
    make(11.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_status_);
    make(11.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING,  &fmt_footer_);
    make(10.5f, DWRITE_FONT_WEIGHT_MEDIUM,    DWRITE_TEXT_ALIGNMENT_TRAILING, &fmt_hint_);
    make(9.5f,  DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_CENTER,   &fmt_info_);

    if (SUCCEEDED(dwrite_factory_->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, 11.0f, L"en-us", &fmt_tip_))) {
        fmt_tip_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        fmt_tip_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        fmt_tip_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }
}

void MainWindow::discard_text_formats() {
    safe_release(fmt_titlebar_);
    safe_release(fmt_tab_);
    safe_release(fmt_section_);
    safe_release(fmt_label_);
    safe_release(fmt_mini_);
    safe_release(fmt_input_);
    safe_release(fmt_btn_);
    safe_release(fmt_action_);
    safe_release(fmt_status_);
    safe_release(fmt_footer_);
    safe_release(fmt_hint_);
    safe_release(fmt_info_);
    safe_release(fmt_tip_);
}

void MainWindow::create_device_resources() {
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

void MainWindow::discard_device_resources() {
    safe_release(brush_);
    safe_release(rt_);
}

bool MainWindow::create() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = MainWindow::wnd_proc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon         = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hIconSm       = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.lpszClassName = kMainClassName;
    RegisterClassExW(&wc);

    const HMONITOR mon = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);

    dpi_ = 96;
    const int initW = static_cast<int>(std::lround(kLogicalW));
    const int initH = static_cast<int>(std::lround(kLogicalH));
    const int posX = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - initW) / 2;
    const int posY = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - initH) / 2;

    hwnd_ = CreateWindowExW(
        0, kMainClassName, L"Pilot",
        kCustomFrameStyle, posX, posY, initW, initH,
        nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;

    dpi_ = GetDpiForWindow(hwnd_);
    if (dpi_ == 0) dpi_ = 96;

    apply_custom_frame(hwnd_, settings_.dark_theme);
    size_client_to_logical(hwnd_, kLogicalW, kLogicalH, dpi_, true);
    apply_always_on_top();
    register_hotkeys(settings_);

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    return true;
}

MainWindow::Layout MainWindow::compute_layout() const noexcept {
    Layout L{};
    const float pad = 14.0f;
    const float cardL = pad;
    const float cardR = kLogicalW - pad;
    const float innerL = cardL + 12.0f;
    const float innerR = cardR - 12.0f;

    // Tab row (y = 46..78, h = 32)
    const float tabY = kTitleBarH + 10.0f;
    const float tabH = 32.0f;
    const float setBtnSz = 32.0f;
    L.settingsBtn = D2D1::RectF(cardR - setBtnSz, tabY, cardR, tabY + setBtnSz);
    L.tabBarBg    = D2D1::RectF(cardL, tabY, L.settingsBtn.left - 8.0f, tabY + tabH);
    const float segPad = 3.0f;
    const float segMid = (L.tabBarBg.left + L.tabBarBg.right) * 0.5f;
    L.tabClicker  = D2D1::RectF(L.tabBarBg.left + segPad, tabY + segPad, segMid - 2.0f, tabY + tabH - segPad);
    L.tabPresser  = D2D1::RectF(segMid + 2.0f, tabY + segPad, L.tabBarBg.right - segPad, tabY + tabH - segPad);

    auto layout_dur4 = [&](float boxTop, float labelTop, D2D1_RECT_F labels[4], D2D1_RECT_F boxes[4]) {
        const float colGap = 8.0f;
        const float colW = ((innerR - innerL) - colGap * 3.0f) * 0.25f;
        for (int i = 0; i < 4; ++i) {
            const float x0 = innerL + i * (colW + colGap);
            labels[i] = D2D1::RectF(x0, labelTop, x0 + colW, labelTop + 14.0f);
            boxes[i]  = D2D1::RectF(x0, boxTop, x0 + colW, boxTop + 28.0f);
        }
    };

    // --- Tab 1: Auto Clicker ---
    float y = tabY + tabH + 10.0f; // 88
    L.cardClickEvery = D2D1::RectF(cardL, y, cardR, y + 84.0f); // 88..172
    layout_dur4(y + 42.0f, y + 25.0f, L.clickDurLabels, L.clickDurBoxes);

    y = L.cardClickEvery.bottom + 12.0f; // 184
    L.cardClickOpts = D2D1::RectF(cardL, y, cardR, y + 158.0f); // 184..342
    const float row1Y = y + 28.0f;
    const float segBtnW = 72.0f;
    L.mouseBtnLabel = D2D1::RectF(innerL, row1Y, innerR - segBtnW * 2.0f - 14.0f, row1Y + 28.0f);
    L.mouseLeftBtn  = D2D1::RectF(innerR - segBtnW * 2.0f - 6.0f, row1Y, innerR - segBtnW - 6.0f, row1Y + 28.0f);
    L.mouseRightBtn = D2D1::RectF(innerR - segBtnW, row1Y, innerR, row1Y + 28.0f);

    const float row2Y = row1Y + 28.0f + 14.0f;
    const float stepW = 28.0f;
    const float amtBoxW = 84.0f;
    L.clickAmtPlus  = D2D1::RectF(innerR - stepW, row2Y, innerR, row2Y + 28.0f);
    L.clickAmtBox   = D2D1::RectF(L.clickAmtPlus.left - 4.0f - amtBoxW, row2Y, L.clickAmtPlus.left - 4.0f, row2Y + 28.0f);
    L.clickAmtMinus = D2D1::RectF(L.clickAmtBox.left - 4.0f - stepW, row2Y, L.clickAmtBox.left - 4.0f, row2Y + 28.0f);
    L.clickAmtLabel = D2D1::RectF(innerL, row2Y, L.clickAmtMinus.left - 8.0f, row2Y + 28.0f);

    const float row3Y = row2Y + 28.0f + 14.0f;
    const float togW = 42.0f;
    const float togH = 22.0f;
    L.clickInfLabel  = D2D1::RectF(innerL, row3Y, innerR - togW - 10.0f, row3Y + 26.0f);
    L.clickInfToggle = D2D1::RectF(innerR - togW, row3Y + 2.0f, innerR, row3Y + 2.0f + togH);

    y = L.cardClickOpts.bottom + 10.0f; // 352
    L.cardLock = D2D1::RectF(cardL, y, cardR, y + 52.0f); // 352..404
    const float lockRow = y + 12.0f;
    const float pickW = 122.0f;
    L.pickLocationBtn = D2D1::RectF(innerR - pickW, lockRow, innerR, lockRow + 28.0f);
    L.lockCoords = D2D1::RectF(L.pickLocationBtn.left - 98.0f, lockRow, L.pickLocationBtn.left - 8.0f, lockRow + 28.0f);
    L.lockToggle = D2D1::RectF(L.lockCoords.left - 8.0f - togW, lockRow + 3.0f, L.lockCoords.left - 8.0f, lockRow + 3.0f + togH);
    L.lockLabel = D2D1::RectF(innerL, lockRow, L.lockToggle.left - 8.0f, lockRow + 28.0f);

    y = L.cardLock.bottom + 10.0f; // 414
    L.cardClickStatus = D2D1::RectF(cardL, y, cardR, y + 42.0f); // 414..456

    // --- Tab 2: Key Presser ---
    y = tabY + tabH + 10.0f; // 88
    L.cardTargetKey = D2D1::RectF(cardL, y, cardR, y + 52.0f); // 88..140
    const float keyBtnW = 136.0f;
    L.targetKeyLabel = D2D1::RectF(innerL, y + 12.0f, innerR - keyBtnW - 8.0f, y + 40.0f);
    L.targetKeyBtn   = D2D1::RectF(innerR - keyBtnW, y + 12.0f, innerR, y + 40.0f);

    y = L.cardTargetKey.bottom + 10.0f; // 150
    L.cardPressEvery = D2D1::RectF(cardL, y, cardR, y + 76.0f); // 150..226
    layout_dur4(y + 38.0f, y + 22.0f, L.pressDurLabels, L.pressDurBoxes);

    y = L.cardPressEvery.bottom + 10.0f; // 236
    L.cardHoldDur = D2D1::RectF(cardL, y, cardR, y + 96.0f); // 236..332
    // Header row: 11 DIPs from the card top to the toggle; title, info icon, and toggle share one center line.
    const float holdHeaderTop = y + 11.0f;
    const float holdHeaderBot = holdHeaderTop + 22.0f;
    const float holdHeaderCy = (holdHeaderTop + holdHeaderBot) * 0.5f;
    L.holdToggle = D2D1::RectF(innerR - 42.0f, holdHeaderTop, innerR, holdHeaderBot);
    L.holdInfoIcon = D2D1::RectF(cardL + 114.0f, holdHeaderCy - 7.0f, cardL + 128.0f, holdHeaderCy + 7.0f);
    layout_dur4(y + 57.0f, y + 41.0f, L.holdDurLabels, L.holdDurBoxes);

    y = L.cardHoldDur.bottom + 10.0f; // 342
    L.cardPressOpts = D2D1::RectF(cardL, y, cardR, y + 86.0f); // 342..428
    const float pRow1 = y + 22.0f;
    L.pressAmtPlus  = D2D1::RectF(innerR - stepW, pRow1, innerR, pRow1 + 26.0f);
    L.pressAmtBox   = D2D1::RectF(L.pressAmtPlus.left - 4.0f - amtBoxW, pRow1, L.pressAmtPlus.left - 4.0f, pRow1 + 26.0f);
    L.pressAmtMinus = D2D1::RectF(L.pressAmtBox.left - 4.0f - stepW, pRow1, L.pressAmtBox.left - 4.0f, pRow1 + 26.0f);
    L.pressAmtLabel = D2D1::RectF(innerL, pRow1, L.pressAmtMinus.left - 8.0f, pRow1 + 26.0f);

    const float pRow2 = pRow1 + 26.0f + 8.0f;

    y = L.cardPressOpts.bottom + 8.0f; // 436
    L.cardPressStatus = D2D1::RectF(cardL, y, cardR, y + 36.0f); // 436..472
    L.pressInfLabel  = D2D1::RectF(innerL, pRow2, innerR - togW - 10.0f, pRow2 + 24.0f);
    L.pressInfToggle = D2D1::RectF(innerR - togW, pRow2 + 1.0f, innerR, pRow2 + 1.0f + togH);

    // Shared Action Button (y = 466..504)
    L.actionBtn = D2D1::RectF(cardL, 482.0f, cardR, 520.0f);

    return L;
}

MainWindow::HitId MainWindow::hit_test(float x, float y) const noexcept {
    const Layout L = compute_layout();
    if (pt_in_rect(L.tabClicker, x, y))  return HitId::TabClicker;
    if (pt_in_rect(L.tabPresser, x, y))  return HitId::TabPresser;
    if (pt_in_rect(L.settingsBtn, x, y)) return HitId::SettingsBtn;

    if (active_tab_ == Tab::AutoClicker) {
        if (pt_in_rect(L.clickDurBoxes[0], x, y)) return HitId::ClickHours;
        if (pt_in_rect(L.clickDurBoxes[1], x, y)) return HitId::ClickMins;
        if (pt_in_rect(L.clickDurBoxes[2], x, y)) return HitId::ClickSecs;
        if (pt_in_rect(L.clickDurBoxes[3], x, y)) return HitId::ClickMs;
        if (pt_in_rect(L.mouseLeftBtn, x, y))     return HitId::MouseLeftBtn;
        if (pt_in_rect(L.mouseRightBtn, x, y))    return HitId::MouseRightBtn;
        if (!settings_.infinite_clicking) {
            if (pt_in_rect(L.clickAmtMinus, x, y)) return HitId::ClickAmountMinus;
            if (pt_in_rect(L.clickAmtBox, x, y))   return HitId::ClickAmountBox;
            if (pt_in_rect(L.clickAmtPlus, x, y))  return HitId::ClickAmountPlus;
        }
        if (pt_in_rect(L.clickInfToggle, x, y))   return HitId::ToggleInfiniteClick;
        if (pt_in_rect(L.lockToggle, x, y))       return HitId::ToggleLockLocation;
        if (pt_in_rect(L.pickLocationBtn, x, y))  return HitId::PickLocationBtn;
        if (pt_in_rect(L.actionBtn, x, y))        return HitId::ActionClickerBtn;
    } else {
        if (pt_in_rect(L.targetKeyBtn, x, y))     return HitId::TargetKeyBtn;
        if (pt_in_rect(L.pressDurBoxes[0], x, y)) return HitId::PressHours;
        if (pt_in_rect(L.pressDurBoxes[1], x, y)) return HitId::PressMins;
        if (pt_in_rect(L.pressDurBoxes[2], x, y)) return HitId::PressSecs;
        if (pt_in_rect(L.pressDurBoxes[3], x, y)) return HitId::PressMs;
        D2D1_RECT_F infoHit = L.holdInfoIcon;
        infoHit.left -= 3.0f; infoHit.top -= 3.0f; infoHit.right += 3.0f; infoHit.bottom += 3.0f;
        if (pt_in_rect(infoHit, x, y))            return HitId::HoldInfoIcon;
        if (pt_in_rect(L.holdToggle, x, y))       return HitId::ToggleHoldEnabled;
        if (settings_.key_hold_enabled) {
        if (pt_in_rect(L.holdDurBoxes[0], x, y))  return HitId::HoldHours;
        if (pt_in_rect(L.holdDurBoxes[1], x, y))  return HitId::HoldMins;
        if (pt_in_rect(L.holdDurBoxes[2], x, y))  return HitId::HoldSecs;
        if (pt_in_rect(L.holdDurBoxes[3], x, y))  return HitId::HoldMs;
        }
        if (!settings_.infinite_pressing) {
            if (pt_in_rect(L.pressAmtMinus, x, y)) return HitId::PressAmountMinus;
            if (pt_in_rect(L.pressAmtBox, x, y))   return HitId::PressAmountBox;
            if (pt_in_rect(L.pressAmtPlus, x, y))  return HitId::PressAmountPlus;
        }
        if (pt_in_rect(L.pressInfToggle, x, y))   return HitId::ToggleInfinitePress;
        if (pt_in_rect(L.actionBtn, x, y))        return HitId::ActionPresserBtn;
    }

    return HitId::None;
}

MainWindow::FieldId MainWindow::hit_to_field(HitId h) noexcept {
    switch (h) {
        case HitId::ClickHours:     return FieldId::ClickHours;
        case HitId::ClickMins:      return FieldId::ClickMins;
        case HitId::ClickSecs:      return FieldId::ClickSecs;
        case HitId::ClickMs:        return FieldId::ClickMs;
        case HitId::ClickAmountBox: return FieldId::ClickAmount;
        case HitId::PressHours:     return FieldId::PressHours;
        case HitId::PressMins:      return FieldId::PressMins;
        case HitId::PressSecs:      return FieldId::PressSecs;
        case HitId::PressMs:        return FieldId::PressMs;
        case HitId::HoldHours:      return FieldId::HoldHours;
        case HitId::HoldMins:       return FieldId::HoldMins;
        case HitId::HoldSecs:       return FieldId::HoldSecs;
        case HitId::HoldMs:         return FieldId::HoldMs;
        case HitId::PressAmountBox: return FieldId::PressAmount;
        default:                    return FieldId::None;
    }
}

std::wstring MainWindow::field_value_text(FieldId f) const {
    if (focused_field_ == f) return edit_buffer_;
    switch (f) {
        case FieldId::ClickHours:  return std::to_wstring(settings_.click_interval.hours);
        case FieldId::ClickMins:   return std::to_wstring(settings_.click_interval.mins);
        case FieldId::ClickSecs:   return std::to_wstring(settings_.click_interval.secs);
        case FieldId::ClickMs:     return std::to_wstring(settings_.click_interval.ms);
        case FieldId::ClickAmount: return std::to_wstring(settings_.click_amount);
        case FieldId::PressHours:  return std::to_wstring(settings_.press_interval.hours);
        case FieldId::PressMins:   return std::to_wstring(settings_.press_interval.mins);
        case FieldId::PressSecs:   return std::to_wstring(settings_.press_interval.secs);
        case FieldId::PressMs:     return std::to_wstring(settings_.press_interval.ms);
        case FieldId::HoldHours:   return std::to_wstring(settings_.hold_duration.hours);
        case FieldId::HoldMins:    return std::to_wstring(settings_.hold_duration.mins);
        case FieldId::HoldSecs:    return std::to_wstring(settings_.hold_duration.secs);
        case FieldId::HoldMs:      return std::to_wstring(settings_.hold_duration.ms);
        case FieldId::PressAmount: return std::to_wstring(settings_.press_amount);
        default:                   return L"";
    }
}

uint32_t MainWindow::field_max_value(FieldId f) const noexcept {
    switch (f) {
        case FieldId::ClickHours:
        case FieldId::PressHours:
        case FieldId::HoldHours:   return kMaxHours;
        case FieldId::ClickMins:
        case FieldId::PressMins:
        case FieldId::HoldMins:    return kMaxMins;
        case FieldId::ClickSecs:
        case FieldId::PressSecs:
        case FieldId::HoldSecs:    return kMaxSecs;
        case FieldId::ClickMs:
        case FieldId::PressMs:
        case FieldId::HoldMs:      return kMaxMs;
        case FieldId::ClickAmount:
        case FieldId::PressAmount: return kMaxAmount;
        default:                   return 0;
    }
}

uint32_t MainWindow::field_min_value(FieldId f) const noexcept {
    if (f == FieldId::ClickAmount || f == FieldId::PressAmount) return kMinAmount;
    return 0;
}

void MainWindow::apply_field_value(FieldId f, uint32_t val) {
    val = std::clamp(val, field_min_value(f), field_max_value(f));
    switch (f) {
        case FieldId::ClickHours:  settings_.click_interval.hours = val; break;
        case FieldId::ClickMins:   settings_.click_interval.mins  = val; break;
        case FieldId::ClickSecs:   settings_.click_interval.secs  = val; break;
        case FieldId::ClickMs:     settings_.click_interval.ms    = val; break;
        case FieldId::ClickAmount: settings_.click_amount         = val; break;
        case FieldId::PressHours:  settings_.press_interval.hours = val; break;
        case FieldId::PressMins:   settings_.press_interval.mins  = val; break;
        case FieldId::PressSecs:   settings_.press_interval.secs  = val; break;
        case FieldId::PressMs:     settings_.press_interval.ms    = val; break;
        case FieldId::HoldHours:   settings_.hold_duration.hours  = val; break;
        case FieldId::HoldMins:    settings_.hold_duration.mins   = val; break;
        case FieldId::HoldSecs:    settings_.hold_duration.secs   = val; break;
        case FieldId::HoldMs:      settings_.hold_duration.ms     = val; break;
        case FieldId::PressAmount: settings_.press_amount         = val; break;
        default: break;
    }
    persist_settings();
}

void MainWindow::focus_field(FieldId f) {
    if (focused_field_ != FieldId::None && focused_field_ != f) {
        commit_focused_field();
    }
    focused_field_ = f;
    if (f != FieldId::None) {
        // Grab current stored value cleanly
        focused_field_ = FieldId::None;
        edit_buffer_ = field_value_text(f);
        focused_field_ = f;
        caret_visible_ = true;
        SetTimer(hwnd_, kCaretTimerId, 530, nullptr);
    } else {
        KillTimer(hwnd_, kCaretTimerId);
        caret_visible_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::commit_focused_field() {
    if (focused_field_ == FieldId::None) return;
    uint32_t val = field_min_value(focused_field_);
    if (!edit_buffer_.empty()) {
        unsigned long long parsed = 0;
        for (wchar_t ch : edit_buffer_) {
            if (ch >= L'0' && ch <= L'9') {
                parsed = std::min<unsigned long long>(parsed * 10ULL + static_cast<unsigned long long>(ch - L'0'), 99999999ULL);
            }
        }
        val = static_cast<uint32_t>(parsed);
    }
    const FieldId target = focused_field_;
    focused_field_ = FieldId::None;
    KillTimer(hwnd_, kCaretTimerId);
    caret_visible_ = false;
    apply_field_value(target, val);
}

void MainWindow::cycle_focus(bool backwards) {
    static constexpr FieldId kClickerOrder[] = {
        FieldId::ClickHours, FieldId::ClickMins, FieldId::ClickSecs, FieldId::ClickMs, FieldId::ClickAmount
    };
    FieldId presserOrder[9] = {
        FieldId::PressHours, FieldId::PressMins, FieldId::PressSecs, FieldId::PressMs,
        FieldId::HoldHours,  FieldId::HoldMins,  FieldId::HoldSecs,  FieldId::HoldMs,
        FieldId::PressAmount
    };
    size_t presserCount = 0;
    auto add_presser = [&](FieldId f) { presserOrder[presserCount++] = f; };
    add_presser(FieldId::PressHours);
    add_presser(FieldId::PressMins);
    add_presser(FieldId::PressSecs);
    add_presser(FieldId::PressMs);
    if (settings_.key_hold_enabled) {
        add_presser(FieldId::HoldHours);
        add_presser(FieldId::HoldMins);
        add_presser(FieldId::HoldSecs);
        add_presser(FieldId::HoldMs);
    }
    if (!settings_.infinite_pressing) add_presser(FieldId::PressAmount);

    const FieldId* list = (active_tab_ == Tab::AutoClicker) ? kClickerOrder : presserOrder;
    size_t count = (active_tab_ == Tab::AutoClicker)
        ? (settings_.infinite_clicking ? 4 : 5)
        : presserCount;

    size_t idx = count;
    for (size_t i = 0; i < count; ++i) {
        if (list[i] == focused_field_) { idx = i; break; }
    }
    size_t next = 0;
    if (idx == count) {
        next = backwards ? (count - 1) : 0;
    } else {
        next = backwards ? ((idx + count - 1) % count) : ((idx + 1) % count);
    }
    focus_field(list[next]);
}

void MainWindow::draw_card(const D2D1_RECT_F& r, const wchar_t* title, const ThemePalette& th) {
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

void MainWindow::draw_outline_button(const D2D1_RECT_F& r, const std::wstring& text,
                                     bool hovered, bool pressed, bool active, bool disabled,
                                     const ThemePalette& th, float radius,
                                     D2D1_COLOR_F* active_override) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
    brush_->SetColor(th.btnBg);
    rt_->FillRoundedRectangle(rr, brush_);

    D2D1_COLOR_F borderCol = th.btnBorder;
    float strokeW = 1.15f;
    if (disabled) {
        borderCol = th.btnDisabledBorder;
        strokeW = 1.0f;
    } else if (active) {
        borderCol = active_override ? *active_override : th.accent;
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

    D2D1_COLOR_F txtCol = th.btnText;
    if (disabled) txtCol = th.btnDisabledText;
    else if (active) txtCol = active_override ? *active_override : th.accent;
    brush_->SetColor(txtCol);
    rt_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt_btn_, r, brush_);
}

void MainWindow::draw_numeric_box(const D2D1_RECT_F& r, const std::wstring& text,
                                  bool focused, bool hovered, bool disabled, const ThemePalette& th) {
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 7.0f, 7.0f);
    brush_->SetColor(th.inputBg);
    rt_->FillRoundedRectangle(rr, brush_);

    D2D1_COLOR_F borderCol = th.inputBorder;
    float strokeW = 1.1f;
    if (disabled) {
        borderCol = th.btnDisabledBorder;
        strokeW = 1.0f;
    } else if (focused) {
        borderCol = th.inputBorderFocus;
        strokeW = 1.75f;
    } else if (hovered) {
        borderCol = th.btnBorderHover;
        strokeW = 1.45f;
    }
    brush_->SetColor(borderCol);
    rt_->DrawRoundedRectangle(rr, brush_, strokeW);

    brush_->SetColor(disabled ? th.btnDisabledText : th.textPrimary);
    rt_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt_input_, r, brush_);

    if (focused && caret_visible_ && !disabled) {
        const float tw = measure_text(dwrite_factory_, fmt_input_, text, r.right - r.left, r.bottom - r.top);
        const float cx = (r.left + r.right) * 0.5f + tw * 0.5f + 1.5f;
        const float caretX = std::min(cx, r.right - 5.0f);
        brush_->SetColor(th.accent);
        rt_->DrawLine(D2D1::Point2F(caretX, r.top + 6.0f), D2D1::Point2F(caretX, r.bottom - 6.0f), brush_, 1.4f);
    }
}

void MainWindow::draw_toggle(const D2D1_RECT_F& r, float anim_t, bool hovered, const ThemePalette& th) {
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

void MainWindow::draw_gear_icon(const D2D1_RECT_F& r, const D2D1_COLOR_F& col) {
    const float cx = (r.left + r.right) * 0.5f;
    const float cy = (r.top + r.bottom) * 0.5f;
    brush_->SetColor(col);
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.2f, 3.2f), brush_, 1.5f);
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 6.2f, 6.2f), brush_, 1.35f);
    constexpr float kPi = 3.14159265f;
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * (kPi * 0.25f);
        const float c = std::cos(a);
        const float s = std::sin(a);
        rt_->DrawLine(D2D1::Point2F(cx + c * 6.0f, cy + s * 6.0f),
                      D2D1::Point2F(cx + c * 8.4f, cy + s * 8.4f), brush_, 1.7f);
    }
}

void MainWindow::draw_heart(float cx, float cy, float size, const D2D1_COLOR_F& col) {
    if (!d2d_factory_) return;
    ID2D1PathGeometry* geo = nullptr;
    if (FAILED(d2d_factory_->CreatePathGeometry(&geo))) return;
    ID2D1GeometrySink* sink = nullptr;
    if (SUCCEEDED(geo->Open(&sink))) {
        const float s = size;
        sink->BeginFigure(D2D1::Point2F(cx, cy + s * 0.72f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddBezier(D2D1::BezierSegment(
            D2D1::Point2F(cx - s * 1.15f, cy + s * 0.05f),
            D2D1::Point2F(cx - s * 1.10f, cy - s * 0.95f),
            D2D1::Point2F(cx, cy - s * 0.30f)));
        sink->AddBezier(D2D1::BezierSegment(
            D2D1::Point2F(cx + s * 1.10f, cy - s * 0.95f),
            D2D1::Point2F(cx + s * 1.15f, cy + s * 0.05f),
            D2D1::Point2F(cx, cy + s * 0.72f)));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        sink->Release();
        brush_->SetColor(col);
        rt_->FillGeometry(geo, brush_);
    }
    geo->Release();
}

void MainWindow::draw_hold_tooltip(const D2D1_RECT_F& anchor, const ThemePalette& th) {
    if (hold_tip_alpha_ <= 0.01f || !dwrite_factory_ || !fmt_tip_) return;
    const wchar_t* text = L"Holds the key down for this duration before releasing. Useful for hold-to-interact prompts.";
    const float maxW = 248.0f;
    const float padX = 10.0f;
    const float padY = 8.0f;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dwrite_factory_->CreateTextLayout(
            text, static_cast<UINT32>(wcslen(text)), fmt_tip_, maxW - padX * 2.0f, 120.0f, &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);
    const float boxW = std::min(maxW, tm.width + padX * 2.0f + 2.0f);
    const float boxH = tm.height + padY * 2.0f;

    float left = anchor.left - 8.0f;
    if (left + boxW > kLogicalW - 14.0f) left = kLogicalW - 14.0f - boxW;
    const float top = anchor.bottom + 6.0f;

    const D2D1_RECT_F rc = D2D1::RectF(left, top, left + boxW, top + boxH);
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, 8.0f, 8.0f);
    D2D1_COLOR_F bg = settings_.dark_theme ? rgb(36, 40, 50) : rgb(24, 28, 36);
    bg.a = 0.96f * hold_tip_alpha_;
    brush_->SetColor(bg);
    rt_->FillRoundedRectangle(rr, brush_);

    D2D1_COLOR_F brd = th.cardBorder;
    brd.a = hold_tip_alpha_;
    brush_->SetColor(brd);
    rt_->DrawRoundedRectangle(rr, brush_, 1.0f);

    brush_->SetColor(rgb(244, 246, 250, hold_tip_alpha_));
    rt_->DrawTextLayout(D2D1::Point2F(left + padX, top + padY), layout, brush_);
    layout->Release();
}

void MainWindow::render() {
    create_device_resources();
    if (!rt_ || !brush_) return;

    const ThemePalette th = get_theme(settings_.dark_theme);
    const Layout L = compute_layout();
    const bool clicker_on = clicker_.is_running();
    const bool presser_on = presser_.is_running();

    rt_->BeginDraw();
    rt_->Clear(th.windowBg);

    draw_custom_titlebar(rt_, brush_, fmt_titlebar_, kLogicalW, L"Pilot",
                         true, hover_caption_, press_caption_, th, settings_.dark_theme);

    // --- Tab row ---
    {
        const D2D1_ROUNDED_RECT barRR = D2D1::RoundedRect(L.tabBarBg, 9.0f, 9.0f);
        brush_->SetColor(th.cardBg);
        rt_->FillRoundedRectangle(barRR, brush_);
        brush_->SetColor(th.cardBorder);
        rt_->DrawRoundedRectangle(barRR, brush_, 1.0f);

        auto paint_tab = [&](const D2D1_RECT_F& r, const wchar_t* label, bool selected,
                             bool hovered, bool pressed, bool running) {
            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, 7.0f, 7.0f);
            brush_->SetColor(selected ? th.inputBg : th.cardBg);
            rt_->FillRoundedRectangle(rr, brush_);
            if (selected) {
                brush_->SetColor(th.accent);
                rt_->DrawRoundedRectangle(rr, brush_, 1.6f);
            } else if (pressed) {
                brush_->SetColor(th.btnBorderPress);
                rt_->DrawRoundedRectangle(rr, brush_, 1.5f);
            } else if (hovered) {
                brush_->SetColor(th.btnBorderHover);
                rt_->DrawRoundedRectangle(rr, brush_, 1.35f);
            }

            brush_->SetColor(selected ? th.accent : th.textSecondary);
            rt_->DrawTextW(label, static_cast<UINT32>(wcslen(label)), fmt_tab_, r, brush_);

            if (running) {
                const float cy = (r.top + r.bottom) * 0.5f;
                brush_->SetColor(th.activeGreen);
                rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.right - 14.0f, cy), 3.6f, 3.6f), brush_);
            }
        };

        paint_tab(L.tabClicker, L"Auto Clicker", active_tab_ == Tab::AutoClicker,
                  hover_id_ == HitId::TabClicker, press_id_ == HitId::TabClicker, clicker_on);
        paint_tab(L.tabPresser, L"Key Presser", active_tab_ == Tab::KeyPresser,
                  hover_id_ == HitId::TabPresser, press_id_ == HitId::TabPresser, presser_on);

        // Settings gear button
        const bool setOpen = settings_wnd_ && settings_wnd_->is_open();
        const bool setHov = hover_id_ == HitId::SettingsBtn;
        const bool setPrs = press_id_ == HitId::SettingsBtn;
        const D2D1_ROUNDED_RECT setRR = D2D1::RoundedRect(L.settingsBtn, 8.0f, 8.0f);
        brush_->SetColor(th.btnBg);
        rt_->FillRoundedRectangle(setRR, brush_);
        brush_->SetColor(setOpen ? th.accent : (setPrs ? th.btnBorderPress : (setHov ? th.btnBorderHover : th.btnBorder)));
        rt_->DrawRoundedRectangle(setRR, brush_, (setOpen || setHov || setPrs) ? 1.6f : 1.1f);
        draw_gear_icon(L.settingsBtn, setOpen ? th.accent : th.btnIcon);
    }

    static constexpr const wchar_t* kUnitLabels[4] = { L"Hours", L"Mins", L"Secs", L"Ms" };

    if (active_tab_ == Tab::AutoClicker) {
        // 1. CLICK EVERY
        draw_card(L.cardClickEvery, L"CLICK EVERY", th);
        const FieldId cFields[4] = { FieldId::ClickHours, FieldId::ClickMins, FieldId::ClickSecs, FieldId::ClickMs };
        const HitId   cHits[4]   = { HitId::ClickHours,   HitId::ClickMins,   HitId::ClickSecs,   HitId::ClickMs };
        for (int i = 0; i < 4; ++i) {
            brush_->SetColor(th.textMuted);
            rt_->DrawTextW(kUnitLabels[i], static_cast<UINT32>(wcslen(kUnitLabels[i])), fmt_mini_, L.clickDurLabels[i], brush_);
            draw_numeric_box(L.clickDurBoxes[i], field_value_text(cFields[i]),
                             focused_field_ == cFields[i], hover_id_ == cHits[i], false, th);
        }

        // 2. CLICK OPTIONS
        draw_card(L.cardClickOpts, L"CLICK OPTIONS", th);
        brush_->SetColor(th.textPrimary);
        rt_->DrawTextW(L"Mouse Button", 12, fmt_label_, L.mouseBtnLabel, brush_);
        draw_outline_button(L.mouseLeftBtn, L"Left",
                            hover_id_ == HitId::MouseLeftBtn, press_id_ == HitId::MouseLeftBtn,
                            settings_.mouse_button == MouseButton::Left, false, th);
        draw_outline_button(L.mouseRightBtn, L"Right",
                            hover_id_ == HitId::MouseRightBtn, press_id_ == HitId::MouseRightBtn,
                            settings_.mouse_button == MouseButton::Right, false, th);

        const bool amtDis = settings_.infinite_clicking;
        brush_->SetColor(amtDis ? th.btnDisabledText : th.textPrimary);
        rt_->DrawTextW(L"Click Amount", 12, fmt_label_, L.clickAmtLabel, brush_);
        draw_outline_button(L.clickAmtMinus, L"-",
                            hover_id_ == HitId::ClickAmountMinus, press_id_ == HitId::ClickAmountMinus,
                            false, amtDis, th);
        draw_numeric_box(L.clickAmtBox, field_value_text(FieldId::ClickAmount),
                         focused_field_ == FieldId::ClickAmount, hover_id_ == HitId::ClickAmountBox, amtDis, th);
        draw_outline_button(L.clickAmtPlus, L"+",
                            hover_id_ == HitId::ClickAmountPlus, press_id_ == HitId::ClickAmountPlus,
                            false, amtDis, th);

        brush_->SetColor(th.textPrimary);
        rt_->DrawTextW(L"Infinite Clicking", 17, fmt_label_, L.clickInfLabel, brush_);
        draw_toggle(L.clickInfToggle, anim_inf_click_, hover_id_ == HitId::ToggleInfiniteClick, th);

        // 3. Lock Click Location
        draw_card(L.cardLock, nullptr, th);
        brush_->SetColor(th.textPrimary);
        rt_->DrawTextW(L"Lock Click Location", 19, fmt_label_, L.lockLabel, brush_);
        draw_toggle(L.lockToggle, anim_lock_, hover_id_ == HitId::ToggleLockLocation, th);

        std::wstring coordTxt;
        if (picking_location_) {
            coordTxt = L"Esc to cancel";
        } else if (settings_.clicker_lock_has_point) {
            coordTxt = std::to_wstring(settings_.clicker_lock_x) + L", " + std::to_wstring(settings_.clicker_lock_y);
        } else {
            coordTxt = L"Not set";
        }
        brush_->SetColor(picking_location_ ? th.accent : th.textSecondary);
        rt_->DrawTextW(coordTxt.c_str(), static_cast<UINT32>(coordTxt.size()), fmt_btn_, L.lockCoords, brush_);

        const std::wstring pickTxt = picking_location_ ? L"Click anywhere..." : L"Pick Location";
        draw_outline_button(L.pickLocationBtn, pickTxt,
                            hover_id_ == HitId::PickLocationBtn, press_id_ == HitId::PickLocationBtn,
                            picking_location_, false, th);

        // 4. Compact Status Summary Strip
        draw_card(L.cardClickStatus, nullptr, th);
        const float dotCy = (L.cardClickStatus.top + L.cardClickStatus.bottom) * 0.5f;
        brush_->SetColor(clicker_on ? th.activeGreen : th.textMuted);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(L.cardClickStatus.left + 16.0f, dotCy), 4.0f, 4.0f), brush_);

        const std::wstring btnName = (settings_.mouse_button == MouseButton::Right) ? L"Right" : L"Left";
        const std::wstring ivText = utf8_to_wide(format_duration_compact(
            duration_to_ms(settings_.click_interval) == 0 ? DurationParts{ 0, 0, 0, 1 } : settings_.click_interval));
        const std::wstring countTxt = settings_.infinite_clicking
            ? L"Infinite"
            : (std::to_wstring(settings_.click_amount) + (settings_.click_amount == 1 ? L" click" : L" clicks"));
        std::wstring summary = (clicker_on ? L"Active  ·  " : L"Ready  ·  ") +
            btnName + L" click every " + ivText + L"  ·  " + countTxt;
        if (settings_.clicker_lock_location) {
            if (settings_.clicker_lock_has_point) {
                summary += L"  ·  Locked (" + std::to_wstring(settings_.clicker_lock_x) + L", " +
                           std::to_wstring(settings_.clicker_lock_y) + L")";
            } else {
                summary += L"  ·  Locked (cursor)";
            }
        }
        brush_->SetColor(clicker_on ? th.textPrimary : th.textSecondary);
        rt_->DrawTextW(summary.c_str(), static_cast<UINT32>(summary.size()), fmt_status_,
                       D2D1::RectF(L.cardClickStatus.left + 28.0f, L.cardClickStatus.top,
                                   L.cardClickStatus.right - 12.0f, L.cardClickStatus.bottom),
                       brush_);

        // 4. Action Button
        const std::wstring hkName = utf8_to_wide(format_hotkey(settings_.clicker_hotkey));
        const std::wstring actTxt = (clicker_on ? L"Stop Clicking (" : L"Start Clicking (") + hkName + L")";
        D2D1_COLOR_F stopCol = th.stopRed;
        const D2D1_ROUNDED_RECT actRR = D2D1::RoundedRect(L.actionBtn, 9.0f, 9.0f);
        brush_->SetColor(th.btnBg);
        rt_->FillRoundedRectangle(actRR, brush_);
        const bool hov = hover_id_ == HitId::ActionClickerBtn;
        const bool prs = press_id_ == HitId::ActionClickerBtn;
        brush_->SetColor(clicker_on ? stopCol : (prs ? th.btnBorderPress : (hov ? th.btnBorderHover : th.accent)));
        rt_->DrawRoundedRectangle(actRR, brush_, (clicker_on || hov || prs) ? 1.9f : 1.5f);
        brush_->SetColor(clicker_on ? stopCol : th.accent);
        rt_->DrawTextW(actTxt.c_str(), static_cast<UINT32>(actTxt.size()), fmt_action_, L.actionBtn, brush_);
    } else {
        // 1. Target Key card
        draw_card(L.cardTargetKey, nullptr, th);
        brush_->SetColor(th.textPrimary);
        rt_->DrawTextW(L"Target Key", 10, fmt_label_, L.targetKeyLabel, brush_);
        const std::wstring keyTxt = capturing_target_key_
            ? L"Press any key..."
            : utf8_to_wide(vk_to_name(settings_.target_key_vk));
        draw_outline_button(L.targetKeyBtn, keyTxt,
                            hover_id_ == HitId::TargetKeyBtn, press_id_ == HitId::TargetKeyBtn,
                            capturing_target_key_, false, th);

        // 2. PRESS EVERY
        draw_card(L.cardPressEvery, L"PRESS EVERY", th);
        const FieldId pFields[4] = { FieldId::PressHours, FieldId::PressMins, FieldId::PressSecs, FieldId::PressMs };
        const HitId   pHits[4]   = { HitId::PressHours,   HitId::PressMins,   HitId::PressSecs,   HitId::PressMs };
        for (int i = 0; i < 4; ++i) {
            brush_->SetColor(th.textMuted);
            rt_->DrawTextW(kUnitLabels[i], static_cast<UINT32>(wcslen(kUnitLabels[i])), fmt_mini_, L.pressDurLabels[i], brush_);
            draw_numeric_box(L.pressDurBoxes[i], field_value_text(pFields[i]),
                             focused_field_ == pFields[i], hover_id_ == pHits[i], false, th);
        }

        // 3. HOLD DURATION (+ "i" tooltip icon)
        draw_card(L.cardHoldDur, nullptr, th);
        {
            const float headerCy = (L.holdToggle.top + L.holdToggle.bottom) * 0.5f;
            brush_->SetColor(th.textMuted);
            const D2D1_RECT_F titleRc = D2D1::RectF(L.cardHoldDur.left + 12.0f, headerCy - 9.0f,
                                                   L.cardHoldDur.right - 12.0f, headerCy + 9.0f);
            rt_->DrawTextW(L"HOLD DURATION", 13, fmt_section_, titleRc, brush_);
        }
        {
            const bool infoHov = hover_id_ == HitId::HoldInfoIcon;
            const float cx = (L.holdInfoIcon.left + L.holdInfoIcon.right) * 0.5f;
            const float cy = (L.holdInfoIcon.top + L.holdInfoIcon.bottom) * 0.5f;
            const float rad = (L.holdInfoIcon.right - L.holdInfoIcon.left) * 0.5f;
            brush_->SetColor(infoHov ? th.accent : th.textMuted);
            rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), brush_, infoHov ? 1.35f : 1.1f);
            rt_->DrawTextW(L"i", 1, fmt_info_, L.holdInfoIcon, brush_);
        }
        draw_toggle(L.holdToggle, anim_hold_enabled_, hover_id_ == HitId::ToggleHoldEnabled, th);
        const bool holdDis = !settings_.key_hold_enabled;
        const FieldId hFields[4] = { FieldId::HoldHours, FieldId::HoldMins, FieldId::HoldSecs, FieldId::HoldMs };
        const HitId   hHits[4]   = { HitId::HoldHours,   HitId::HoldMins,   HitId::HoldSecs,   HitId::HoldMs };
        for (int i = 0; i < 4; ++i) {
            brush_->SetColor(holdDis ? th.btnDisabledText : th.textMuted);
            rt_->DrawTextW(kUnitLabels[i], static_cast<UINT32>(wcslen(kUnitLabels[i])), fmt_mini_, L.holdDurLabels[i], brush_);
            draw_numeric_box(L.holdDurBoxes[i], field_value_text(hFields[i]),
                             focused_field_ == hFields[i], hover_id_ == hHits[i], holdDis, th);
        }

        // 4. REPEAT OPTIONS
        draw_card(L.cardPressOpts, L"REPEAT OPTIONS", th);
        const bool pDis = settings_.infinite_pressing;
        brush_->SetColor(pDis ? th.btnDisabledText : th.textPrimary);
        rt_->DrawTextW(L"Press Amount", 12, fmt_label_, L.pressAmtLabel, brush_);
        draw_outline_button(L.pressAmtMinus, L"-",
                            hover_id_ == HitId::PressAmountMinus, press_id_ == HitId::PressAmountMinus,
                            false, pDis, th);
        draw_numeric_box(L.pressAmtBox, field_value_text(FieldId::PressAmount),
                         focused_field_ == FieldId::PressAmount, hover_id_ == HitId::PressAmountBox, pDis, th);
        draw_outline_button(L.pressAmtPlus, L"+",
                            hover_id_ == HitId::PressAmountPlus, press_id_ == HitId::PressAmountPlus,
                            false, pDis, th);

        brush_->SetColor(th.textPrimary);
        rt_->DrawTextW(L"Infinite Presses", 16, fmt_label_, L.pressInfLabel, brush_);
        draw_toggle(L.pressInfToggle, anim_inf_press_, hover_id_ == HitId::ToggleInfinitePress, th);

        // 5. Action Button
        const std::wstring hkName = utf8_to_wide(format_hotkey(settings_.presser_hotkey));
        const std::wstring actTxt = (presser_on ? L"Stop Pressing (" : L"Start Pressing (") + hkName + L")";
        D2D1_COLOR_F stopCol = th.stopRed;
        const D2D1_ROUNDED_RECT actRR = D2D1::RoundedRect(L.actionBtn, 9.0f, 9.0f);
        brush_->SetColor(th.btnBg);
        rt_->FillRoundedRectangle(actRR, brush_);
        const bool hov = hover_id_ == HitId::ActionPresserBtn;
        const bool prs = press_id_ == HitId::ActionPresserBtn;
        brush_->SetColor(presser_on ? stopCol : (prs ? th.btnBorderPress : (hov ? th.btnBorderHover : th.accent)));
        rt_->DrawRoundedRectangle(actRR, brush_, (presser_on || hov || prs) ? 1.9f : 1.5f);
        brush_->SetColor(presser_on ? stopCol : th.accent);
        rt_->DrawTextW(actTxt.c_str(), static_cast<UINT32>(actTxt.size()), fmt_action_, L.actionBtn, brush_);

        // Key Presser status strip
        draw_card(L.cardPressStatus, nullptr, th);
        const float pDotCy = (L.cardPressStatus.top + L.cardPressStatus.bottom) * 0.5f;
        brush_->SetColor(presser_on ? th.activeGreen : th.textMuted);
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(L.cardPressStatus.left + 16.0f, pDotCy), 4.0f, 4.0f), brush_);
        const std::wstring keyName = utf8_to_wide(vk_to_name(settings_.target_key_vk));
        const std::wstring pIv = utf8_to_wide(format_duration_compact(
            duration_to_ms(settings_.press_interval) == 0 ? DurationParts{ 0, 0, 0, 1 } : settings_.press_interval));
        const std::wstring pCount = settings_.infinite_pressing
            ? L"Infinite"
            : (std::to_wstring(settings_.press_amount) + (settings_.press_amount == 1 ? L" press" : L" presses"));
        std::wstring pSummary = (presser_on ? L"Active  ·  " : L"Ready  ·  ") +
            keyName + L" every " + pIv + L"  ·  " + pCount;
        if (settings_.key_hold_enabled && duration_to_ms(settings_.hold_duration) > 0) {
            pSummary += L"  ·  Hold " + utf8_to_wide(format_duration_compact(settings_.hold_duration));
        }
        brush_->SetColor(presser_on ? th.textPrimary : th.textSecondary);
        const D2D1_RECT_F statusRc = D2D1::RectF(L.cardPressStatus.left + 28.0f, L.cardPressStatus.top,
                                                 L.cardPressStatus.right - 12.0f, L.cardPressStatus.bottom);
        IDWriteTextLayout* statusLayout = nullptr;
        if (dwrite_factory_ && fmt_status_ &&
            SUCCEEDED(dwrite_factory_->CreateTextLayout(
                pSummary.c_str(), static_cast<UINT32>(pSummary.size()), fmt_status_,
                statusRc.right - statusRc.left, statusRc.bottom - statusRc.top, &statusLayout))) {
            const std::wstring prefix = presser_on ? L"Active  ·  " : L"Ready  ·  ";
            const DWRITE_TEXT_RANGE keyRange{
                static_cast<UINT32>(prefix.size()),
                static_cast<UINT32>(keyName.size())
            };
            statusLayout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, keyRange);
            rt_->DrawTextLayout(D2D1::Point2F(statusRc.left, statusRc.top), statusLayout, brush_);
            statusLayout->Release();
        } else {
            rt_->DrawTextW(pSummary.c_str(), static_cast<UINT32>(pSummary.size()), fmt_status_, statusRc, brush_);
        }

        // Hold Duration Tooltip (rendered on top)
        draw_hold_tooltip(L.holdInfoIcon, th);
    }

    // --- Footer (y = 452..476) ---
    {
        const float footerTop = 528.0f;
        const float footerBot = 552.0f;
        const float footerMid = (footerTop + footerBot) * 0.5f;

        const std::wstring hkHint =
            utf8_to_wide(format_hotkey(settings_.clicker_hotkey)) + L" Click  ·  " +
            utf8_to_wide(format_hotkey(settings_.presser_hotkey)) + L" Key";
        const float hintW = measure_text(dwrite_factory_, fmt_hint_, hkHint, 220.0f, footerBot - footerTop);
        const float hintRight = kLogicalW - 14.0f;
        const float hintLeft = hintRight - hintW;
        brush_->SetColor(th.textMuted);
        rt_->DrawTextW(hkHint.c_str(), static_cast<UINT32>(hkHint.size()), fmt_hint_,
                       D2D1::RectF(hintLeft - 4.0f, footerTop, hintRight, footerBot), brush_);

        const wchar_t* brand = L"Made by pixelat3 ";
        const UINT32 brandLen = static_cast<UINT32>(wcslen(brand));
        IDWriteTextLayout* layout = nullptr;
        if (SUCCEEDED(dwrite_factory_->CreateTextLayout(brand, brandLen, fmt_footer_, 200.0f, footerBot - footerTop, &layout))) {
            DWRITE_TEXT_METRICS tm{};
            layout->GetMetrics(&tm);
            const float heartW = 11.0f;
            const float totalW = tm.width + heartW;
            float startX = (kLogicalW - totalW) * 0.5f;
            const float maxX = hintLeft - 10.0f - totalW;
            if (startX > maxX && maxX > 14.0f) startX = maxX;
            brush_->SetColor(th.textMuted);
            rt_->DrawTextLayout(D2D1::Point2F(startX, footerTop), layout, brush_);
            draw_heart(startX + tm.width + heartW * 0.5f, footerMid + 0.5f, 5.5f, th.heartRed);
            layout->Release();
        }
    }

    draw_window_border(rt_, brush_, kLogicalW, kLogicalH, th);

    const HRESULT hr = rt_->EndDraw();
    if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
        discard_device_resources();
    }
}

void MainWindow::toggle_clicker(bool from_ui) {
    commit_focused_field();
    if (clicker_.is_running()) {
        clicker_.stop();
    } else {
        ClickerEngine::Config cfg{};
        cfg.interval_ms      = effective_interval_ms(settings_.click_interval);
        cfg.button           = settings_.mouse_button;
        cfg.amount           = settings_.click_amount;
        cfg.infinite         = settings_.infinite_clicking;
        cfg.initial_delay_ms = from_ui ? 60 : 0;
        cfg.lock_location    = settings_.clicker_lock_location;
        cfg.lock_has_point   = settings_.clicker_lock_has_point;
        cfg.lock_x           = settings_.clicker_lock_x;
        cfg.lock_y           = settings_.clicker_lock_y;
        clicker_.start(cfg, hwnd_, kMsgClickerFinished);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::toggle_presser(bool from_ui) {
    commit_focused_field();
    if (presser_.is_running()) {
        presser_.stop();
    } else {
        KeyPresserEngine::Config cfg{};
        cfg.target_vk        = settings_.target_key_vk;
        cfg.interval_ms      = effective_interval_ms(settings_.press_interval);
        cfg.hold_ms          = settings_.key_hold_enabled ? duration_to_ms(settings_.hold_duration) : 0;
        cfg.amount           = settings_.press_amount;
        cfg.infinite         = settings_.infinite_pressing;
        cfg.initial_delay_ms = from_ui ? 60 : 0;
        presser_.start(cfg, hwnd_, kMsgPresserFinished);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::toggle_settings_window() {
    if (!settings_wnd_) return;
    if (settings_wnd_->is_open()) {
        settings_wnd_->close();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    SettingsWindow::Callbacks cbs{};
    cbs.on_settings_changed = [this](const AppSettings& updated) {
        const bool dark_changed = (settings_.dark_theme != updated.dark_theme);
        const bool top_changed  = (settings_.always_on_top != updated.always_on_top);
        settings_.clicker_hotkey = updated.clicker_hotkey;
        settings_.presser_hotkey = updated.presser_hotkey;
        settings_.always_on_top  = updated.always_on_top;
        settings_.dark_theme     = updated.dark_theme;
        persist_settings();
        if (dark_changed) apply_custom_frame(hwnd_, settings_.dark_theme);
        if (top_changed)  apply_always_on_top();
        InvalidateRect(hwnd_, nullptr, FALSE);
    };
    cbs.on_hotkey_capture_state = [this](bool capturing) {
        hotkeys_suspended_ = capturing;
        if (capturing) unregister_hotkeys();
        else register_hotkeys(settings_);
    };
    cbs.on_rebind_hotkeys = [this](const AppSettings& updated) {
        return register_hotkeys(updated);
    };
    cbs.on_modal_dialog = [this](bool open) {
        suspend_topmost_for_dialog(open);
    };
    cbs.on_closed = [this]() {
        InvalidateRect(hwnd_, nullptr, FALSE);
    };

    settings_wnd_->show(hwnd_, settings_, std::move(cbs));
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::persist_settings() {
    sanitize_settings(settings_);
    save_settings_to_disk(settings_);
}

void MainWindow::apply_always_on_top() {
    const HWND insertAfter = settings_.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST;
    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    if (hwnd_) SetWindowPos(hwnd_, insertAfter, 0, 0, 0, 0, flags);
    if (settings_wnd_ && settings_wnd_->is_open()) {
        SetWindowPos(settings_wnd_->hwnd(), insertAfter, 0, 0, 0, 0, flags);
    }
}

void MainWindow::suspend_topmost_for_dialog(bool dialog_open) {
    if (!settings_.always_on_top) return;
    const HWND insertAfter = dialog_open ? HWND_NOTOPMOST : HWND_TOPMOST;
    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    if (hwnd_) SetWindowPos(hwnd_, insertAfter, 0, 0, 0, 0, flags);
    if (settings_wnd_ && settings_wnd_->is_open()) {
        SetWindowPos(settings_wnd_->hwnd(), insertAfter, 0, 0, 0, 0, flags);
    }
}

void MainWindow::unregister_hotkeys() {
    if (!hwnd_) return;
    UnregisterHotKey(hwnd_, kHotkeyClickerId);
    UnregisterHotKey(hwnd_, kHotkeyPresserId);
}

std::string MainWindow::register_hotkeys(const AppSettings& s) {
    if (!hwnd_) return "";
    unregister_hotkeys();
    std::string err;
    if (!RegisterHotKey(hwnd_, kHotkeyClickerId, to_win32_mods(s.clicker_hotkey.modifiers), s.clicker_hotkey.vk)) {
        err = "Could not register Clicker hotkey (" + format_hotkey(s.clicker_hotkey) + ")";
        log_line(err);
    }
    if (!RegisterHotKey(hwnd_, kHotkeyPresserId, to_win32_mods(s.presser_hotkey.modifiers), s.presser_hotkey.vk)) {
        const std::string e2 = "Could not register Key Presser hotkey (" + format_hotkey(s.presser_hotkey) + ")";
        log_line(e2);
        if (!err.empty()) err += "; ";
        err += e2;
    }
    return err;
}

void MainWindow::start_anim_timer() {
    if (hwnd_ && !anim_timer_on_) {
        SetTimer(hwnd_, kAnimTimerId, 16, nullptr);
        anim_timer_on_ = true;
    }
}

void MainWindow::step_animations() {
    auto step = [](float& cur, float target, float k) -> bool {
        const float d = target - cur;
        if (std::fabs(d) < 0.01f) {
            cur = target;
            return false;
        }
        cur += d * k;
        return true;
    };

    const bool tipWant = (active_tab_ == Tab::KeyPresser && hover_id_ == HitId::HoldInfoIcon);
    bool busy = false;
    busy |= step(anim_inf_click_, settings_.infinite_clicking ? 1.0f : 0.0f, 0.28f);
    busy |= step(anim_inf_press_, settings_.infinite_pressing ? 1.0f : 0.0f, 0.28f);
    busy |= step(anim_hold_enabled_, settings_.key_hold_enabled ? 1.0f : 0.0f, 0.28f);
    busy |= step(anim_lock_, settings_.clicker_lock_location ? 1.0f : 0.0f, 0.28f);
    busy |= step(hold_tip_alpha_, tipWant ? 1.0f : 0.0f, 0.25f);

    if (!busy && anim_timer_on_) {
        KillTimer(hwnd_, kAnimTimerId);
        anim_timer_on_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::handle_target_key_capture(WPARAM vk) {
    const uint32_t key = static_cast<uint32_t>(vk);
    if (key == VK_ESCAPE) {
        capturing_target_key_ = false;
        hotkeys_suspended_ = false;
        register_hotkeys(settings_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!is_valid_target_vk(key)) return;

    settings_.target_key_vk = key;
    capturing_target_key_ = false;
    hotkeys_suspended_ = false;
    register_hotkeys(settings_);
    persist_settings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}


namespace {
MainWindow* g_pick_owner = nullptr;
}

void MainWindow::unhook_pick_hooks() {
    if (pick_mouse_hook_) {
        UnhookWindowsHookEx(pick_mouse_hook_);
        pick_mouse_hook_ = nullptr;
    }
    if (pick_keyboard_hook_) {
        UnhookWindowsHookEx(pick_keyboard_hook_);
        pick_keyboard_hook_ = nullptr;
    }
    if (g_pick_owner == this) g_pick_owner = nullptr;
    swallow_left_up_ = false;
    swallow_right_up_ = false;
    swallow_esc_up_ = false;
}

void MainWindow::begin_pick_location() {
    if (picking_location_) {
        cancel_pick_location();
        return;
    }
    commit_focused_field();
    picking_location_ = true;
    hotkeys_suspended_ = true;
    unregister_hotkeys();
    swallow_left_up_ = false;
    swallow_right_up_ = false;
    swallow_esc_up_ = false;
    g_pick_owner = this;
    pick_mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, &MainWindow::pick_mouse_hook, GetModuleHandleW(nullptr), 0);
    pick_keyboard_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, &MainWindow::pick_keyboard_hook, GetModuleHandleW(nullptr), 0);
    if (!pick_mouse_hook_) {
        cancel_pick_location();
        return;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::cancel_pick_location() {
    if (!picking_location_ && !pick_mouse_hook_ && !pick_keyboard_hook_) return;
    const bool was_picking = picking_location_;
    picking_location_ = false;
    if (pick_keyboard_hook_) {
        UnhookWindowsHookEx(pick_keyboard_hook_);
        pick_keyboard_hook_ = nullptr;
    }
    // Keep the mouse hook until a swallowed button-up arrives.
    if (!swallow_left_up_ && !swallow_right_up_) {
        unhook_pick_hooks();
    }
    if (was_picking) {
        hotkeys_suspended_ = false;
        register_hotkeys(settings_);
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::finish_pick_location(bool captured) {
    if (!captured) {
        cancel_pick_location();
        return;
    }
    settings_.clicker_lock_x = picked_x_;
    settings_.clicker_lock_y = picked_y_;
    settings_.clicker_lock_has_point = true;
    settings_.clicker_lock_location = true;
    picking_location_ = false;
    // Keep the mouse hook until the matching button-up is swallowed.
    if (pick_keyboard_hook_) {
        UnhookWindowsHookEx(pick_keyboard_hook_);
        pick_keyboard_hook_ = nullptr;
    }
    hotkeys_suspended_ = false;
    register_hotkeys(settings_);
    persist_settings();
    start_anim_timer();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

LRESULT CALLBACK MainWindow::pick_mouse_hook(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && g_pick_owner) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        const bool injected = info && (info->flags & LLMHF_INJECTED);
        MainWindow* self = g_pick_owner;
        if (!injected && info) {
            if (wParam == WM_LBUTTONDOWN && self->picking_location_) {
                self->picked_x_ = info->pt.x;
                self->picked_y_ = info->pt.y;
                self->swallow_left_up_ = true;
                if (self->hwnd_) PostMessageW(self->hwnd_, WM_APP + 110, 0, 0);
                return 1;
            }
            if (wParam == WM_LBUTTONUP && self->swallow_left_up_) {
                self->swallow_left_up_ = false;
                if (self->hwnd_) PostMessageW(self->hwnd_, WM_APP + 112, 0, 0);
                return 1;
            }
            if (wParam == WM_RBUTTONDOWN && self->picking_location_) {
                self->swallow_right_up_ = true;
                if (self->hwnd_) PostMessageW(self->hwnd_, WM_APP + 111, 0, 0);
                return 1;
            }
            if (wParam == WM_RBUTTONUP && self->swallow_right_up_) {
                self->swallow_right_up_ = false;
                if (self->hwnd_) PostMessageW(self->hwnd_, WM_APP + 112, 0, 0);
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK MainWindow::pick_keyboard_hook(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && g_pick_owner) {
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        MainWindow* self = g_pick_owner;
        if (info && info->vkCode == VK_ESCAPE) {
            if ((wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) && self->picking_location_) {
                self->swallow_esc_up_ = true;
                if (self->hwnd_) PostMessageW(self->hwnd_, WM_APP + 111, 0, 0);
                return 1;
            }
            if ((wParam == WM_KEYUP || wParam == WM_SYSKEYUP) && self->swallow_esc_up_) {
                self->swallow_esc_up_ = false;
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK MainWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handle_message(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    const float scale = static_cast<float>(dpi_ ? dpi_ : 96) / 96.0f;

    switch (msg) {
        case WM_NCCALCSIZE:
            return custom_frame_nccalcsize(hwnd_, wParam, lParam);

        case WM_NCHITTEST:
            return custom_frame_nchittest(hwnd_, lParam, dpi_, kLogicalW, true);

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

        case WM_HOTKEY:
            if (hotkeys_suspended_) return 0;
            if (static_cast<int>(wParam) == kHotkeyClickerId) {
                toggle_clicker(false);
                return 0;
            }
            if (static_cast<int>(wParam) == kHotkeyPresserId) {
                toggle_presser(false);
                return 0;
            }
            break;

        case kMsgClickerFinished:
        case kMsgPresserFinished:
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_APP + 110:
            finish_pick_location(true);
            return 0;

        case WM_APP + 111:
            cancel_pick_location();
            return 0;

        case WM_APP + 112:
            if (!swallow_left_up_ && !swallow_right_up_) {
                if (pick_mouse_hook_) {
                    UnhookWindowsHookEx(pick_mouse_hook_);
                    pick_mouse_hook_ = nullptr;
                }
                if (g_pick_owner == this) {
                    // owner cleared below if no hooks remain
                }
                if (!pick_mouse_hook_ && !pick_keyboard_hook_ && g_pick_owner == this) {
                    g_pick_owner = nullptr;
                }
            }
            return 0;

        case WM_MOUSEMOVE: {
            if (!mouse_tracked_) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
                TrackMouseEvent(&tme);
                mouse_tracked_ = true;
            }
            const float x = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
            const float y = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;
            const CaptionBtn cap = hit_caption_button(x, y, kLogicalW, true);
            const HitId hit = (cap == CaptionBtn::None) ? hit_test(x, y) : HitId::None;
            if (cap != hover_caption_ || hit != hover_id_) {
                const bool tipChanged = (hit == HitId::HoldInfoIcon) != (hover_id_ == HitId::HoldInfoIcon);
                hover_caption_ = cap;
                hover_id_ = hit;
                if (tipChanged) start_anim_timer();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracked_ = false;
            if (hover_caption_ != CaptionBtn::None || hover_id_ != HitId::None) {
                const bool wasTip = (hover_id_ == HitId::HoldInfoIcon);
                hover_caption_ = CaptionBtn::None;
                hover_id_ = HitId::None;
                if (wasTip) start_anim_timer();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                const FieldId fld = hit_to_field(hover_id_);
                if (fld != FieldId::None) {
                    SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                } else if (hover_id_ != HitId::None || hover_caption_ != CaptionBtn::None) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                } else {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                }
                return TRUE;
            }
            break;

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd_);
            const float x = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
            const float y = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;

            if (capturing_target_key_) {
                capturing_target_key_ = false;
                hotkeys_suspended_ = false;
                register_hotkeys(settings_);
            }

            const CaptionBtn cap = hit_caption_button(x, y, kLogicalW, true);
            if (cap != CaptionBtn::None) {
                commit_focused_field();
                press_caption_ = cap;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            const HitId hit = hit_test(x, y);
            const FieldId fld = hit_to_field(hit);
            if (fld != FieldId::None) {
                focus_field(fld);
                return 0;
            }

            commit_focused_field();
            press_id_ = hit;
            if (press_id_ != HitId::None) SetCapture(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_LBUTTONUP: {
            if (GetCapture() == hwnd_) ReleaseCapture();
            const float x = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
            const float y = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;

            if (press_caption_ != CaptionBtn::None) {
                const CaptionBtn cap = hit_caption_button(x, y, kLogicalW, true);
                const CaptionBtn was = press_caption_;
                press_caption_ = CaptionBtn::None;
                if (cap == was) {
                    if (cap == CaptionBtn::Minimize) {
                        ShowWindow(hwnd_, SW_MINIMIZE);
                        return 0;
                    }
                    if (cap == CaptionBtn::Close) {
                        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                        return 0;
                    }
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            const HitId hit = hit_test(x, y);
            const HitId was = press_id_;
            press_id_ = HitId::None;

            if (hit == was && hit != HitId::None) {
                switch (hit) {
                    case HitId::TabClicker:
                        active_tab_ = Tab::AutoClicker;
                        hold_tip_alpha_ = 0.0f;
                        break;
                    case HitId::TabPresser:
                        if (picking_location_) cancel_pick_location();
                        active_tab_ = Tab::KeyPresser;
                        break;
                    case HitId::SettingsBtn:
                        toggle_settings_window();
                        break;
                    case HitId::MouseLeftBtn:
                        settings_.mouse_button = MouseButton::Left;
                        persist_settings();
                        break;
                    case HitId::MouseRightBtn:
                        settings_.mouse_button = MouseButton::Right;
                        persist_settings();
                        break;
                    case HitId::ClickAmountMinus:
                        if (settings_.click_amount > kMinAmount) {
                            --settings_.click_amount;
                            persist_settings();
                        }
                        break;
                    case HitId::ClickAmountPlus:
                        if (settings_.click_amount < kMaxAmount) {
                            ++settings_.click_amount;
                            persist_settings();
                        }
                        break;
                    case HitId::ToggleInfiniteClick:
                        settings_.infinite_clicking = !settings_.infinite_clicking;
                        persist_settings();
                        start_anim_timer();
                        break;
                    case HitId::ToggleLockLocation:
                        settings_.clicker_lock_location = !settings_.clicker_lock_location;
                        persist_settings();
                        start_anim_timer();
                        break;
                    case HitId::PickLocationBtn:
                        begin_pick_location();
                        break;
                    case HitId::ActionClickerBtn:
                        toggle_clicker(true);
                        break;
                    case HitId::TargetKeyBtn:
                        capturing_target_key_ = true;
                        hotkeys_suspended_ = true;
                        unregister_hotkeys();
                        break;
                    case HitId::PressAmountMinus:
                        if (settings_.press_amount > kMinAmount) {
                            --settings_.press_amount;
                            persist_settings();
                        }
                        break;
                    case HitId::PressAmountPlus:
                        if (settings_.press_amount < kMaxAmount) {
                            ++settings_.press_amount;
                            persist_settings();
                        }
                        break;
                    case HitId::ToggleInfinitePress:
                        settings_.infinite_pressing = !settings_.infinite_pressing;
                        persist_settings();
                        start_anim_timer();
                        break;
                    case HitId::ToggleHoldEnabled:
                        settings_.key_hold_enabled = !settings_.key_hold_enabled;
                        if (!settings_.key_hold_enabled &&
                            (focused_field_ == FieldId::HoldHours || focused_field_ == FieldId::HoldMins ||
                             focused_field_ == FieldId::HoldSecs || focused_field_ == FieldId::HoldMs)) {
                            commit_focused_field();
                        }
                        persist_settings();
                        start_anim_timer();
                        break;
                    case HitId::ActionPresserBtn:
                        toggle_presser(true);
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
            if (capturing_target_key_) {
                handle_target_key_capture(wParam);
                return 0;
            }
            if (focused_field_ != FieldId::None) {
                if (wParam == VK_TAB) {
                    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    cycle_focus(shift);
                    return 0;
                }
                if (wParam == VK_RETURN || wParam == VK_ESCAPE) {
                    commit_focused_field();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    return 0;
                }
                if (wParam == VK_BACK) {
                    if (!edit_buffer_.empty()) {
                        edit_buffer_.pop_back();
                        caret_visible_ = true;
                        // Persist live as user edits
                        uint32_t val = field_min_value(focused_field_);
                        if (!edit_buffer_.empty()) {
                            unsigned long long p = 0;
                            for (wchar_t ch : edit_buffer_) p = p * 10ULL + static_cast<unsigned long long>(ch - L'0');
                            val = static_cast<uint32_t>(std::min<unsigned long long>(p, field_max_value(focused_field_)));
                        }
                        apply_field_value(focused_field_, val);
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                    return 0;
                }
            }
            break;

        case WM_CHAR:
            if (focused_field_ != FieldId::None && !capturing_target_key_) {
                const wchar_t ch = static_cast<wchar_t>(wParam);
                if (ch >= L'0' && ch <= L'9') {
                    const size_t maxDigits = (field_max_value(focused_field_) <= 999u) ? 3u : 6u;
                    if (edit_buffer_ == L"0") edit_buffer_.clear();
                    if (edit_buffer_.size() < maxDigits) {
                        edit_buffer_.push_back(ch);
                        unsigned long long p = 0;
                        for (wchar_t d : edit_buffer_) p = p * 10ULL + static_cast<unsigned long long>(d - L'0');
                        const uint32_t clamped = static_cast<uint32_t>(std::min<unsigned long long>(p, field_max_value(focused_field_)));
                        edit_buffer_ = std::to_wstring(clamped);
                        apply_field_value(focused_field_, clamped);
                        caret_visible_ = true;
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                    return 0;
                }
            }
            break;

        case WM_KILLFOCUS:
            if (focused_field_ != FieldId::None) {
                commit_focused_field();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            if (capturing_target_key_) {
                capturing_target_key_ = false;
                hotkeys_suspended_ = false;
                register_hotkeys(settings_);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_TIMER:
            if (wParam == kAnimTimerId) {
                step_animations();
                return 0;
            }
            if (wParam == kCaretTimerId) {
                caret_visible_ = !caret_visible_;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;

        case WM_CLOSE:
            unhook_pick_hooks();
            picking_location_ = false;
            commit_focused_field();
            clicker_.stop();
            presser_.stop();
            save_settings_to_disk(settings_);
            if (settings_wnd_) settings_wnd_->close();
            DestroyWindow(hwnd_);
            return 0;

        case WM_DESTROY:
            unhook_pick_hooks();
            picking_location_ = false;
            unregister_hotkeys();
            if (anim_timer_on_) {
                KillTimer(hwnd_, kAnimTimerId);
                anim_timer_on_ = false;
            }
            KillTimer(hwnd_, kCaretTimerId);
            discard_device_resources();
            hwnd_ = nullptr;
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace pilot

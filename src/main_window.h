#pragma once

#include "chrome.h"
#include "clicker_engine.h"
#include "key_presser_engine.h"
#include "settings.h"
#include "settings_window.h"
#include "theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <memory>
#include <string>
#include <windows.h>

namespace pilot {

class MainWindow {
public:
    MainWindow(ID2D1Factory* d2d_factory, IDWriteFactory* dwrite_factory, const AppSettings& initial_settings);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool create();
    HWND hwnd() const noexcept { return hwnd_; }
    const AppSettings& settings() const noexcept { return settings_; }

private:
    static constexpr float kLogicalW = 456.0f;
    static constexpr float kLogicalH = 582.0f;

    static constexpr int      kHotkeyClickerId = 1;
    static constexpr int      kHotkeyPresserId = 2;
    static constexpr UINT_PTR kAnimTimerId     = 1;
    static constexpr UINT_PTR kCaretTimerId    = 2;

    enum class Tab {
        AutoClicker = 0,
        KeyPresser  = 1
    };

    enum class FieldId {
        None = 0,
        ClickHours,
        ClickMins,
        ClickSecs,
        ClickMs,
        ClickAmount,
        PressHours,
        PressMins,
        PressSecs,
        PressMs,
        HoldHours,
        HoldMins,
        HoldSecs,
        HoldMs,
        PressAmount
    };

    enum class HitId {
        None = 0,
        TabClicker,
        TabPresser,
        SettingsBtn,

        // Auto Clicker tab
        ClickHours,
        ClickMins,
        ClickSecs,
        ClickMs,
        MouseLeftBtn,
        MouseRightBtn,
        ClickAmountMinus,
        ClickAmountBox,
        ClickAmountPlus,
        ToggleInfiniteClick,
        ToggleLockLocation,
        PickLocationBtn,
        ActionClickerBtn,

        // Key Presser tab
        TargetKeyBtn,
        PressHours,
        PressMins,
        PressSecs,
        PressMs,
        HoldHours,
        HoldMins,
        HoldSecs,
        HoldMs,
        HoldInfoIcon,
        ToggleHoldEnabled,
        PressAmountMinus,
        PressAmountBox,
        PressAmountPlus,
        ToggleInfinitePress,
        ActionPresserBtn
    };

    struct Layout {
        // Tab bar
        D2D1_RECT_F tabBarBg{};
        D2D1_RECT_F tabClicker{};
        D2D1_RECT_F tabPresser{};
        D2D1_RECT_F settingsBtn{};

        // Auto Clicker tab
        D2D1_RECT_F cardClickEvery{};
        D2D1_RECT_F clickDurBoxes[4]{};
        D2D1_RECT_F clickDurLabels[4]{};

        D2D1_RECT_F cardClickOpts{};
        D2D1_RECT_F mouseBtnLabel{};
        D2D1_RECT_F mouseLeftBtn{};
        D2D1_RECT_F mouseRightBtn{};
        D2D1_RECT_F clickAmtLabel{};
        D2D1_RECT_F clickAmtMinus{};
        D2D1_RECT_F clickAmtBox{};
        D2D1_RECT_F clickAmtPlus{};
        D2D1_RECT_F clickInfLabel{};
        D2D1_RECT_F clickInfToggle{};

        D2D1_RECT_F cardLock{};
        D2D1_RECT_F lockLabel{};
        D2D1_RECT_F lockToggle{};
        D2D1_RECT_F lockCoords{};
        D2D1_RECT_F pickLocationBtn{};

        D2D1_RECT_F cardClickStatus{};

        // Key Presser tab
        D2D1_RECT_F cardTargetKey{};
        D2D1_RECT_F targetKeyLabel{};
        D2D1_RECT_F targetKeyBtn{};

        D2D1_RECT_F cardPressEvery{};
        D2D1_RECT_F pressDurBoxes[4]{};
        D2D1_RECT_F pressDurLabels[4]{};

        D2D1_RECT_F cardHoldDur{};
        D2D1_RECT_F holdInfoIcon{};
        D2D1_RECT_F holdToggle{};
        D2D1_RECT_F holdKeyLabel{};
        D2D1_RECT_F holdDurBoxes[4]{};
        D2D1_RECT_F holdDurLabels[4]{};

        D2D1_RECT_F cardPressOpts{};
        D2D1_RECT_F pressAmtLabel{};
        D2D1_RECT_F pressAmtMinus{};
        D2D1_RECT_F pressAmtBox{};
        D2D1_RECT_F pressAmtPlus{};
        D2D1_RECT_F pressInfLabel{};
        D2D1_RECT_F pressInfToggle{};
        D2D1_RECT_F cardPressStatus{};

        // Shared Action Button + Footer
        D2D1_RECT_F actionBtn{};
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void create_device_resources();
    void discard_device_resources();
    void create_text_formats();
    void discard_text_formats();

    Layout compute_layout() const noexcept;
    HitId hit_test(float dipX, float dipY) const noexcept;
    static FieldId hit_to_field(HitId h) noexcept;

    void render();
    void draw_card(const D2D1_RECT_F& r, const wchar_t* title, const ThemePalette& th);
    void draw_outline_button(const D2D1_RECT_F& r, const std::wstring& text,
                             bool hovered, bool pressed, bool active, bool disabled,
                             const ThemePalette& th, float radius = 7.0f,
                             D2D1_COLOR_F* active_override = nullptr);
    void draw_numeric_box(const D2D1_RECT_F& r, const std::wstring& text,
                          bool focused, bool hovered, bool disabled, const ThemePalette& th);
    void draw_toggle(const D2D1_RECT_F& r, float anim_t, bool hovered, const ThemePalette& th);
    void draw_gear_icon(const D2D1_RECT_F& r, const D2D1_COLOR_F& col);
    void draw_heart(float cx, float cy, float size, const D2D1_COLOR_F& col);
    void draw_hold_tooltip(const D2D1_RECT_F& anchor, const ThemePalette& th);

    void focus_field(FieldId f);
    void commit_focused_field();
    std::wstring field_value_text(FieldId f) const;
    uint32_t field_max_value(FieldId f) const noexcept;
    uint32_t field_min_value(FieldId f) const noexcept;
    void apply_field_value(FieldId f, uint32_t val);
    void cycle_focus(bool backwards);

    void toggle_clicker(bool from_ui);
    void toggle_presser(bool from_ui);
    void toggle_settings_window();

    void persist_settings();
    void apply_always_on_top();
    void suspend_topmost_for_dialog(bool dialog_open);
    void unregister_hotkeys();
    std::string register_hotkeys(const AppSettings& s);

    void start_anim_timer();
    void step_animations();
    void handle_target_key_capture(WPARAM vk);

    void begin_pick_location();
    void finish_pick_location(bool captured);
    void cancel_pick_location();
    void unhook_pick_hooks();
    static LRESULT CALLBACK pick_mouse_hook(int code, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK pick_keyboard_hook(int code, WPARAM wParam, LPARAM lParam);

    ID2D1Factory*                  d2d_factory_    = nullptr;
    IDWriteFactory*                dwrite_factory_ = nullptr;
    ID2D1HwndRenderTarget*         rt_             = nullptr;
    ID2D1SolidColorBrush*          brush_          = nullptr;

    IDWriteTextFormat*             fmt_titlebar_   = nullptr;
    IDWriteTextFormat*             fmt_tab_        = nullptr;
    IDWriteTextFormat*             fmt_section_    = nullptr;
    IDWriteTextFormat*             fmt_label_      = nullptr;
    IDWriteTextFormat*             fmt_mini_       = nullptr;
    IDWriteTextFormat*             fmt_input_      = nullptr;
    IDWriteTextFormat*             fmt_btn_        = nullptr;
    IDWriteTextFormat*             fmt_action_     = nullptr;
    IDWriteTextFormat*             fmt_status_     = nullptr;
    IDWriteTextFormat*             fmt_footer_     = nullptr;
    IDWriteTextFormat*             fmt_hint_       = nullptr;
    IDWriteTextFormat*             fmt_info_       = nullptr;
    IDWriteTextFormat*             fmt_tip_        = nullptr;

    HWND                           hwnd_           = nullptr;
    UINT                           dpi_            = 96;

    AppSettings                    settings_{};
    Tab                            active_tab_     = Tab::AutoClicker;

    ClickerEngine                  clicker_;
    KeyPresserEngine               presser_;
    std::unique_ptr<SettingsWindow> settings_wnd_;

    HitId                          hover_id_       = HitId::None;
    HitId                          press_id_       = HitId::None;
    CaptionBtn                     hover_caption_  = CaptionBtn::None;
    CaptionBtn                     press_caption_  = CaptionBtn::None;
    bool                           mouse_tracked_  = false;

    FieldId                        focused_field_  = FieldId::None;
    std::wstring                   edit_buffer_;
    bool                           caret_visible_  = false;
    bool                           capturing_target_key_ = false;
    bool                           hotkeys_suspended_    = false;
    bool                           picking_location_     = false;
    bool                           swallow_left_up_      = false;
    bool                           swallow_right_up_     = false;
    bool                           swallow_esc_up_       = false;
    int                            picked_x_             = 0;
    int                            picked_y_             = 0;
    HHOOK                          pick_mouse_hook_      = nullptr;
    HHOOK                          pick_keyboard_hook_   = nullptr;

    float                          anim_inf_click_ = 0.0f;
    float                          anim_lock_      = 0.0f;
    float                          anim_hold_enabled_ = 0.0f;
    float                          anim_inf_press_ = 0.0f;
    float                          hold_tip_alpha_ = 0.0f;
    bool                           anim_timer_on_  = false;
};

} // namespace pilot

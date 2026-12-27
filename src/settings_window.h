#pragma once

#include "chrome.h"
#include "settings.h"
#include "theme.h"

#include <d2d1.h>
#include <dwrite.h>
#include <functional>
#include <string>
#include <windows.h>

namespace pilot {

class SettingsWindow {
public:
    struct Callbacks {
        std::function<void(const AppSettings&)>        on_settings_changed;
        std::function<void(bool capturing)>            on_hotkey_capture_state;
        std::function<std::string(const AppSettings&)> on_rebind_hotkeys;
        std::function<void(bool dialog_open)>          on_modal_dialog;
        std::function<void()>                          on_closed;
    };

    SettingsWindow(ID2D1Factory* d2d_factory, IDWriteFactory* dwrite_factory);
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    void show(HWND owner, const AppSettings& current_settings, Callbacks callbacks);
    void close();
    bool is_open() const noexcept { return hwnd_ != nullptr && IsWindow(hwnd_); }
    HWND hwnd() const noexcept { return hwnd_; }

    void sync_settings(const AppSettings& settings);

private:
    static constexpr float kLogicalW = 340.0f;
    static constexpr float kLogicalH = 368.0f;
    static constexpr UINT_PTR kAnimTimerId = 1;

    enum class HitId {
        None,
        ClickerHotkeyBtn,
        PresserHotkeyBtn,
        ToggleAlwaysOnTop,
        ToggleDarkTheme,
        ChangeDataFolder,
        VersionLink
    };

    struct Layout {
        D2D1_RECT_F cardHotkeys{};
        D2D1_RECT_F clickerHotkeyBtn{};
        D2D1_RECT_F presserHotkeyBtn{};
        D2D1_RECT_F clickerLabel{};
        D2D1_RECT_F presserLabel{};

        D2D1_RECT_F cardAppearance{};
        D2D1_RECT_F toggleAlwaysOnTop{};
        D2D1_RECT_F toggleDarkTheme{};
        D2D1_RECT_F alwaysOnTopLabel{};
        D2D1_RECT_F darkLabel{};

        D2D1_RECT_F cardData{};
        D2D1_RECT_F dataLabel{};
        D2D1_RECT_F changeDataBtn{};

        D2D1_RECT_F versionBtn{};
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void create_device_resources();
    void discard_device_resources();
    void create_text_formats();
    void discard_text_formats();

    Layout compute_layout() const noexcept;
    HitId hit_test(float dipX, float dipY) const noexcept;

    void render();
    void draw_card(const D2D1_RECT_F& r, const wchar_t* title, const ThemePalette& th);
    void draw_outline_button(const D2D1_RECT_F& r, const std::wstring& text,
                             bool hovered, bool pressed, bool active,
                             const ThemePalette& th, float radius = 7.0f);
    void draw_toggle(const D2D1_RECT_F& r, float anim_t, bool hovered, const ThemePalette& th);
    void draw_path_tooltip(const D2D1_RECT_F& anchor, const ThemePalette& th);

    void commit_settings(bool rebind_hotkeys);
    void start_anim_timer();
    void step_animations();
    void handle_hotkey_capture(WPARAM vk);

    ID2D1Factory*           d2d_factory_    = nullptr;
    IDWriteFactory*         dwrite_factory_ = nullptr;
    ID2D1HwndRenderTarget*  rt_             = nullptr;
    ID2D1SolidColorBrush*   brush_          = nullptr;

    IDWriteTextFormat*      fmt_titlebar_   = nullptr;
    IDWriteTextFormat*      fmt_section_    = nullptr;
    IDWriteTextFormat*      fmt_label_      = nullptr;
    IDWriteTextFormat*      fmt_btn_        = nullptr;
    IDWriteTextFormat*      fmt_version_    = nullptr;
    IDWriteTextFormat*      fmt_notice_     = nullptr;
    IDWriteTextFormat*      fmt_tip_        = nullptr;

    HWND                    hwnd_           = nullptr;
    UINT                    dpi_            = 96;

    AppSettings             settings_{};
    Callbacks               callbacks_{};

    HitId                   hover_id_       = HitId::None;
    HitId                   press_id_       = HitId::None;
    CaptionBtn              hover_caption_  = CaptionBtn::None;
    CaptionBtn              press_caption_  = CaptionBtn::None;
    bool                    mouse_tracked_  = false;

    int                     capturing_hotkey_ = 0; // 0 = none, 1 = clicker, 2 = presser
    std::wstring            notice_text_;
    bool                    notice_is_error_  = false;

    float                   anim_topmost_     = 0.0f;
    float                   anim_dark_        = 0.0f;
    bool                    anim_timer_on_    = false;
};

} // namespace pilot

#pragma once

#include "settings.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <windows.h>

namespace pilot {

inline constexpr UINT kMsgClickerFinished = WM_APP + 101;
inline constexpr UINT kMsgPresserFinished = WM_APP + 102;

class ClickerEngine {
public:
    struct Config {
        uint64_t    interval_ms      = 100;
        MouseButton button           = MouseButton::Left;
        uint32_t    amount           = 100;
        bool        infinite         = false;
        uint32_t    initial_delay_ms = 0;
        bool        lock_location    = false;
        bool        lock_has_point   = false;
        int         lock_x           = 0;
        int         lock_y           = 0;
    };

    ClickerEngine() = default;
    ~ClickerEngine();

    ClickerEngine(const ClickerEngine&) = delete;
    ClickerEngine& operator=(const ClickerEngine&) = delete;

    void start(const Config& cfg, HWND notify_hwnd, UINT finish_msg);
    void stop();
    bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }

private:
    void worker(Config cfg, HWND notify_hwnd, UINT finish_msg);
    bool interruptible_wait_ms(uint64_t ms) const noexcept;

    std::atomic<bool> running_{ false };
    std::atomic<bool> stop_requested_{ false };
    std::thread       thread_;
};

} // namespace pilot

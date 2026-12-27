#pragma once

#include "settings.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <windows.h>

namespace pilot {

class KeyPresserEngine {
public:
    struct Config {
        uint32_t target_vk        = 'E';
        uint64_t interval_ms      = 500;
        uint64_t hold_ms          = 0;
        uint32_t amount           = 10;
        bool     infinite         = false;
        uint32_t initial_delay_ms = 0;
    };

    KeyPresserEngine() = default;
    ~KeyPresserEngine();

    KeyPresserEngine(const KeyPresserEngine&) = delete;
    KeyPresserEngine& operator=(const KeyPresserEngine&) = delete;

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

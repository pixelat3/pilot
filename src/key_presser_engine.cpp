#include "key_presser_engine.h"
#include "logger.h"

#include <mmsystem.h>

namespace pilot {

namespace {

struct TimerPeriodGuard {
    explicit TimerPeriodGuard(UINT period) noexcept : period_(period) {
        active_ = (timeBeginPeriod(period_) == TIMERR_NOERROR);
    }
    ~TimerPeriodGuard() {
        if (active_) timeEndPeriod(period_);
    }
    UINT period_;
    bool active_ = false;
};

int64_t qpc_now() noexcept {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

int64_t qpc_freq() noexcept {
    static const int64_t freq = []() {
        LARGE_INTEGER li{};
        QueryPerformanceFrequency(&li);
        return li.QuadPart > 0 ? li.QuadPart : 1000000LL;
    }();
    return freq;
}

void send_key_event(uint32_t vk, bool key_up) noexcept {
    INPUT inp{};
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = static_cast<WORD>(vk & 0xFFu);
    inp.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk & 0xFFu, MAPVK_VK_TO_VSC));
    DWORD flags = 0;
    if (is_extended_vk(vk)) flags |= KEYEVENTF_EXTENDEDKEY;
    if (key_up) flags |= KEYEVENTF_KEYUP;
    inp.ki.dwFlags = flags;
    SendInput(1, &inp, sizeof(INPUT));
}

} // namespace

KeyPresserEngine::~KeyPresserEngine() {
    stop();
}

void KeyPresserEngine::start(const Config& cfg, HWND notify_hwnd, UINT finish_msg) {
    stop();
    stop_requested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    thread_ = std::thread(&KeyPresserEngine::worker, this, cfg, notify_hwnd, finish_msg);
}

void KeyPresserEngine::stop() {
    stop_requested_.store(true, std::memory_order_release);
    if (thread_.joinable()) {
        thread_.join();
    }
    running_.store(false, std::memory_order_release);
}

bool KeyPresserEngine::interruptible_wait_ms(uint64_t ms) const noexcept {
    if (ms == 0) return !stop_requested_.load(std::memory_order_acquire);
    const int64_t freq = qpc_freq();
    const int64_t target = qpc_now() + static_cast<int64_t>((static_cast<double>(ms) * static_cast<double>(freq)) / 1000.0);

    while (!stop_requested_.load(std::memory_order_acquire)) {
        const int64_t rem = target - qpc_now();
        if (rem <= 0) return true;
        const double rem_ms = (static_cast<double>(rem) * 1000.0) / static_cast<double>(freq);
        if (rem_ms > 12.0) {
            Sleep(10);
        } else if (rem_ms > 2.0) {
            Sleep(1);
        } else {
            SwitchToThread();
        }
    }
    return false;
}

void KeyPresserEngine::worker(Config cfg, HWND notify_hwnd, UINT finish_msg) {
    TimerPeriodGuard guard(1);
    const uint64_t interval = cfg.interval_ms < 1ULL ? 1ULL : cfg.interval_ms;

    log_line("Key Presser started (key=" + vk_to_name(cfg.target_vk) +
             ", interval=" + std::to_string(interval) + "ms, hold=" + std::to_string(cfg.hold_ms) + "ms, " +
             (cfg.infinite ? "infinite" : ("amount=" + std::to_string(cfg.amount))) + ")");

    if (cfg.initial_delay_ms > 0) {
        if (!interruptible_wait_ms(cfg.initial_delay_ms)) {
            running_.store(false, std::memory_order_release);
            return;
        }
    }

    uint32_t completed = 0;
    while (!stop_requested_.load(std::memory_order_acquire)) {
        send_key_event(cfg.target_vk, false);

        bool hold_completed = true;
        if (cfg.hold_ms > 0) {
            hold_completed = interruptible_wait_ms(cfg.hold_ms);
        }

        // Always release the key, even if stopped mid-hold, so keys never stick.
        send_key_event(cfg.target_vk, true);

        if (!hold_completed || stop_requested_.load(std::memory_order_acquire)) {
            break;
        }

        ++completed;
        if (!cfg.infinite && completed >= cfg.amount) {
            break;
        }
        if (!interruptible_wait_ms(interval)) {
            break;
        }
    }

    const bool finished_naturally = !stop_requested_.load(std::memory_order_acquire);
    running_.store(false, std::memory_order_release);
    log_line("Key Presser stopped (presses=" + std::to_string(completed) + ")");

    if (finished_naturally && notify_hwnd && IsWindow(notify_hwnd)) {
        PostMessageW(notify_hwnd, finish_msg, 0, 0);
    }
}

} // namespace pilot

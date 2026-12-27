#include "clicker_engine.h"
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

void send_mouse_click(MouseButton btn, bool lock_location, int lock_x, int lock_y) noexcept {
    if (lock_location) {
        SetCursorPos(lock_x, lock_y);
    }

    INPUT inputs[2]{};
    inputs[0].type = INPUT_MOUSE;
    inputs[1].type = INPUT_MOUSE;
    if (btn == MouseButton::Right) {
        inputs[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
        inputs[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    } else {
        inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    }
    SendInput(2, inputs, sizeof(INPUT));
}

} // namespace

ClickerEngine::~ClickerEngine() {
    stop();
}

void ClickerEngine::start(const Config& cfg, HWND notify_hwnd, UINT finish_msg) {
    stop();
    stop_requested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    thread_ = std::thread(&ClickerEngine::worker, this, cfg, notify_hwnd, finish_msg);
}

void ClickerEngine::stop() {
    stop_requested_.store(true, std::memory_order_release);
    if (thread_.joinable()) {
        thread_.join();
    }
    running_.store(false, std::memory_order_release);
}

bool ClickerEngine::interruptible_wait_ms(uint64_t ms) const noexcept {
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

void ClickerEngine::worker(Config cfg, HWND notify_hwnd, UINT finish_msg) {
    TimerPeriodGuard guard(1);
    const uint64_t interval = cfg.interval_ms < 1ULL ? 1ULL : cfg.interval_ms;

    log_line("Auto Clicker started (" + std::string(cfg.button == MouseButton::Right ? "Right" : "Left") +
             ", interval=" + std::to_string(interval) + "ms, " +
             (cfg.infinite ? "infinite" : ("amount=" + std::to_string(cfg.amount))) + ")");

    if (cfg.initial_delay_ms > 0) {
        if (!interruptible_wait_ms(cfg.initial_delay_ms)) {
            running_.store(false, std::memory_order_release);
            return;
        }
    }

    int target_x = cfg.lock_x;
    int target_y = cfg.lock_y;
    if (cfg.lock_location && !cfg.lock_has_point) {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            target_x = pt.x;
            target_y = pt.y;
        }
    }
    if (cfg.lock_location) {
        log_line("Auto Clicker locked to (" + std::to_string(target_x) + ", " + std::to_string(target_y) + ")");
    }

    uint32_t completed = 0;
    while (!stop_requested_.load(std::memory_order_acquire)) {
        send_mouse_click(cfg.button, cfg.lock_location, target_x, target_y);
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
    log_line("Auto Clicker stopped (clicks=" + std::to_string(completed) + ")");

    if (finished_naturally && notify_hwnd && IsWindow(notify_hwnd)) {
        PostMessageW(notify_hwnd, finish_msg, 0, 0);
    }
}

} // namespace pilot

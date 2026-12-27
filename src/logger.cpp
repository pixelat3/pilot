#include "logger.h"
#include "data_folder.h"

#include <cstdio>
#include <mutex>
#include <windows.h>

namespace pilot {

namespace {

std::mutex g_log_mutex;
HANDLE g_log_file = INVALID_HANDLE_VALUE;

void open_locked() {
    if (g_log_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log_file);
        g_log_file = INVALID_HANDLE_VALUE;
    }
    const std::wstring path = log_file_path();
    g_log_file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

} // namespace

void logger_init() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    open_locked();
}

void logger_reopen() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    open_locked();
}

void logger_shutdown() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_log_file);
        CloseHandle(g_log_file);
        g_log_file = INVALID_HANDLE_VALUE;
    }
}

void log_line(const std::string& message) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log_file == INVALID_HANDLE_VALUE) open_locked();
    if (g_log_file == INVALID_HANDLE_VALUE) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char prefix[40];
    std::snprintf(prefix, sizeof(prefix), "[%04u-%02u-%02u %02u:%02u:%02u.%03u] ",
                  st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    std::string line = std::string(prefix) + message + "\r\n";
    DWORD written = 0;
    WriteFile(g_log_file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

} // namespace pilot

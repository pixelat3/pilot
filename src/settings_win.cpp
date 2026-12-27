#include "settings_win.h"
#include "data_folder.h"
#include "logger.h"

#include <windows.h>

namespace pilot {

AppSettings load_settings_from_disk() {
    const std::wstring path = settings_file_path();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const AppSettings def = default_settings();
        save_settings_to_disk(def);
        return def;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > 256 * 1024) {
        CloseHandle(h);
        return default_settings();
    }

    std::string content(static_cast<size_t>(size.QuadPart), '\0');
    DWORD got = 0;
    const BOOL ok = ReadFile(h, content.data(), static_cast<DWORD>(content.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok) return default_settings();
    content.resize(got);
    return parse_settings(content);
}

bool save_settings_to_disk(const AppSettings& s) {
    const std::wstring path = settings_file_path();
    const std::string data = serialize_settings(s);

    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                           nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        log_line("Failed to open settings.ini for writing");
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    FlushFileBuffers(h);
    CloseHandle(h);
    return ok && written == data.size();
}

} // namespace pilot

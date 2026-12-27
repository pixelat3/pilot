#include "data_folder.h"
#include "logger.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <windows.h>

#include <vector>

namespace pilot {

namespace {

std::wstring g_data_folder;

std::wstring known_folder(REFKNOWNFOLDERID id, int csidl) {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path) {
        std::wstring out(path);
        CoTaskMemFree(path);
        return out;
    }
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, buf))) {
        return buf;
    }
    return {};
}

std::wstring join_path(const std::wstring& dir, const wchar_t* leaf) {
    if (dir.empty()) return leaf;
    if (dir.back() == L'\\' || dir.back() == L'/') return dir + leaf;
    return dir + L"\\" + leaf;
}

bool directory_exists(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool ensure_directory(const std::wstring& path) {
    if (path.empty()) return false;
    if (directory_exists(path)) return true;

    std::wstring current;
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        const bool sep = path[i] == L'\\' || path[i] == L'/';
        const bool last = i + 1 == path.size();
        if ((sep || last) && current.size() > 3) {
            std::wstring part = current;
            while (!part.empty() && (part.back() == L'\\' || part.back() == L'/')) part.pop_back();
            if (part.size() > 2 && !directory_exists(part)) {
                CreateDirectoryW(part.c_str(), nullptr);
            }
        }
    }
    return directory_exists(path);
}

bool drive_available(const std::wstring& path) {
    if (path.size() >= 2 && path[1] == L':') {
        wchar_t root[4] = { path[0], L':', L'\\', L'\0' };
        const UINT type = GetDriveTypeW(root);
        return type != DRIVE_NO_ROOT_DIR && type != DRIVE_UNKNOWN;
    }
    return true;
}

std::string wide_to_utf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::wstring desktop_default_folder() {
    const std::wstring desktop = known_folder(FOLDERID_Desktop, CSIDL_DESKTOPDIRECTORY);
    return join_path(desktop, L"Pilot");
}

std::wstring pointer_file_path() {
    const std::wstring local = known_folder(FOLDERID_LocalAppData, CSIDL_LOCAL_APPDATA);
    const std::wstring dir = join_path(local, L"Pilot");
    ensure_directory(dir);
    return join_path(dir, L"data_dir.txt");
}

std::string read_file_utf8(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > 64 * 1024) {
        CloseHandle(h);
        return {};
    }
    std::string content(static_cast<size_t>(size.QuadPart), '\0');
    DWORD got = 0;
    const BOOL ok = ReadFile(h, content.data(), static_cast<DWORD>(content.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok) return {};
    content.resize(got);
    return content;
}

bool write_file_utf8(const std::wstring& path, const std::string& content) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    FlushFileBuffers(h);
    CloseHandle(h);
    return ok && written == content.size();
}

bool write_pointer(const std::wstring& folder) {
    std::string text = wide_to_utf8(folder);
    text.push_back('\n');
    return write_file_utf8(pointer_file_path(), text);
}

void copy_if_present(const std::wstring& from, const std::wstring& to) {
    if (from == to) return;
    if (GetFileAttributesW(from.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    CopyFileW(from.c_str(), to.c_str(), FALSE);
}

} // namespace

void init_data_folder() {
    const std::string saved_raw = read_file_utf8(pointer_file_path());
    const std::string saved = parse_pointer_file_text(saved_raw);
    if (is_plausible_folder_path(saved)) {
        const std::wstring candidate = utf8_to_wide(saved);
        if (drive_available(candidate) && ensure_directory(candidate)) {
            g_data_folder = candidate;
            return;
        }
    }

    const std::wstring def = desktop_default_folder();
    if (ensure_directory(def)) {
        g_data_folder = def;
        write_pointer(g_data_folder);
        return;
    }

    // Fallback to %LOCALAPPDATA%\Pilot if Desktop is unavailable.
    const std::wstring local = known_folder(FOLDERID_LocalAppData, CSIDL_LOCAL_APPDATA);
    const std::wstring fallback = join_path(local, L"Pilot");
    ensure_directory(fallback);
    g_data_folder = fallback;
    write_pointer(g_data_folder);
}

std::wstring get_data_folder() {
    if (g_data_folder.empty()) init_data_folder();
    return g_data_folder;
}

std::wstring settings_file_path() {
    return join_path(get_data_folder(), L"settings.ini");
}

std::wstring log_file_path() {
    return join_path(get_data_folder(), L"pilot.log");
}

bool set_data_folder(const std::wstring& new_folder) {
    if (new_folder.empty()) return false;
    std::wstring clean = new_folder;
    while (clean.size() > 3 && (clean.back() == L'\\' || clean.back() == L'/')) {
        clean.pop_back();
    }
    if (!drive_available(clean) || !ensure_directory(clean)) return false;

    const std::wstring old_settings = settings_file_path();
    const std::wstring old_log = log_file_path();

    const std::wstring new_settings = join_path(clean, L"settings.ini");
    const std::wstring new_log = join_path(clean, L"pilot.log");

    copy_if_present(old_settings, new_settings);
    copy_if_present(old_log, new_log);

    g_data_folder = clean;
    if (!write_pointer(g_data_folder)) {
        return false;
    }
    logger_reopen();
    log_line("Data folder changed to " + wide_to_utf8(g_data_folder));
    return true;
}

bool pick_data_folder(void* owner_hwnd, std::wstring& out_folder) {
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || !dialog) return false;

    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"Choose Pilot Data Folder");

    hr = dialog->Show(static_cast<HWND>(owner_hwnd));
    if (FAILED(hr)) {
        dialog->Release();
        return false;
    }

    IShellItem* item = nullptr;
    hr = dialog->GetResult(&item);
    dialog->Release();
    if (FAILED(hr) || !item) return false;

    PWSTR path = nullptr;
    hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
    item->Release();
    if (FAILED(hr) || !path) return false;
    out_folder = path;
    CoTaskMemFree(path);
    return !out_folder.empty();
}

} // namespace pilot

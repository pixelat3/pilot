#pragma once

#include <string>

namespace pilot {

// Pure helpers (unit-tested on all platforms).
std::string parse_pointer_file_text(const std::string& raw);
bool is_plausible_folder_path(const std::string& path);

#ifdef _WIN32
void init_data_folder();
std::wstring get_data_folder();
std::wstring settings_file_path();
std::wstring log_file_path();
bool set_data_folder(const std::wstring& new_folder);
bool pick_data_folder(void* owner_hwnd, std::wstring& out_folder);
#endif

} // namespace pilot

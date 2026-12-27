#include "data_folder.h"

#include <cctype>

namespace pilot {

std::string parse_pointer_file_text(const std::string& raw) {
    std::string s = raw;
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    const size_t nl = s.find_first_of("\r\n");
    if (nl != std::string::npos) s.resize(nl);

    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    s = s.substr(a, b - a);

    while (s.size() > 3 && (s.back() == '\\' || s.back() == '/')) {
        s.pop_back();
    }
    return s;
}

bool is_plausible_folder_path(const std::string& path) {
    if (path.size() < 3) return false;
    if (path.find('\0') != std::string::npos) return false;
    // Windows drive path (e.g. C:...) or UNC path (\servershare)
    const bool drive = std::isalpha(static_cast<unsigned char>(path[0])) &&
                       path[1] == ':' &&
                       (path[2] == '\\' || path[2] == '/');
    const bool unc = path[0] == '\\' && path[1] == '\\' && path.size() >= 5;
    return drive || unc;
}

} // namespace pilot

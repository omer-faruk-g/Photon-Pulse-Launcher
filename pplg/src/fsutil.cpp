// fsutil.cpp — fsutil.h.
#include "fsutil.h"

#include <cctype>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace pplg {

fs::path from_utf8(const std::string& s) {
#ifdef _WIN32
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return fs::path(w);
#else
    return fs::path(s);
#endif
}

std::string to_utf8(const fs::path& p) {
#ifdef _WIN32
    const std::wstring& w = p.native();
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
#else
    return p.string();
#endif
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string ext_lower(const fs::path& p) { return lower(to_utf8(p.extension())); }

bool read_file(const fs::path& p, std::string& out, std::uintmax_t maxBytes) {
    std::error_code ec;
    const std::uintmax_t n = fs::file_size(p, ec);
    if (ec || n > maxBytes) return false;
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(static_cast<std::size_t>(n), '\0');
    if (n > 0 && !f.read(&out[0], static_cast<std::streamsize>(n))) return out.clear(), false;
    return true;
}

void lower_priority() {
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);  // G/Ç ve bellek önceliği de düşer
#else
    setpriority(PRIO_PROCESS, 0, 10);
#endif
}

} // namespace pplg

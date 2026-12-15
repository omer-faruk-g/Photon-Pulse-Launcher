// fsutil.cpp — fsutil.h.
#include "fsutil.h"

#include <cctype>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#endif
#ifdef __APPLE__
#include <sys/xattr.h>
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

bool path_inside(const fs::path& base, const fs::path& p) {
    std::error_code e1, e2;
    const fs::path b = fs::weakly_canonical(fs::absolute(base, e1), e1);
    const fs::path q = fs::weakly_canonical(fs::absolute(p, e2), e2);
    if (e1 || e2 || b.empty() || q.empty()) return false;
    auto bi = b.begin(), qi = q.begin();
    for (; bi != b.end(); ++bi, ++qi) {
        if (bi->empty()) continue;  // "/a/b/" sonundaki boş parça
        if (qi == q.end()) return false;
#if defined(_WIN32) || defined(__APPLE__)
        if (lower(to_utf8(*bi)) != lower(to_utf8(*qi))) return false;  // NTFS / APFS (varsayılan) büyük/küçük harf duyarsız
#else
        if (*bi != *qi) return false;
#endif
    }
    return true;
}

std::wstring quote_windows_arg(const std::wstring& a) {
    std::wstring o = L"\"";
    std::size_t bs = 0;
    for (const wchar_t c : a) {
        if (c == L'\\') {
            ++bs;
            continue;
        }
        if (c == L'"') o.append(bs * 2 + 1, L'\\');
        else o.append(bs, L'\\');
        bs = 0;
        o += c;
    }
    o.append(bs * 2, L'\\');  // kapanış tırnağından önceki ters eğik çizgiler ikilenir
    return o + L'"';
}

void lower_priority() {
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);  // G/Ç ve bellek önceliği de düşer
#elif defined(__APPLE__)
    setpriority(PRIO_PROCESS, 0, 10);
    setpriority(PRIO_DARWIN_PROCESS, 0, PRIO_DARWIN_BG);  // v7.0: macOS arka plan sınıfı (G/Ç ve E çekirdekleri)
#else
    setpriority(PRIO_PROCESS, 0, 10);
#endif
}

bool quarantine_attr(const fs::path& p, std::string& value) {
    value.clear();
#ifdef __APPLE__
    char buf[512];
    const ssize_t n = getxattr(p.c_str(), "com.apple.quarantine", buf, sizeof(buf), 0, XATTR_NOFOLLOW);
    if (n <= 0) return false;
    value.assign(buf, static_cast<std::size_t>(n));
    return true;
#else
    (void)p;
    return false;
#endif
}

} // namespace pplg

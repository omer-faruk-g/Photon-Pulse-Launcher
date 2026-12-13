// report.cpp — report.h.
#include "report.h"

#include <cstdio>

namespace pplg {
namespace {

// Geçerli bir UTF-8 dizisinin uzunluğu (1-4) ya da 0.
int utf8_len(const std::string& s, std::size_t i) {
    const auto b = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned c = b(i);
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    for (int k = 1; k < n; ++k)
        if ((b(i + k) & 0xC0) != 0x80) return 0;
    if (n == 2 && c < 0xC2) return 0;
    return n;
}

} // namespace

std::string json_str(const std::string& s) {
    std::string o = "\"";
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const int n = utf8_len(s, i);
        if (n == 0) {
            o += "\\ufffd";
            ++i;
            continue;
        }
        if (n > 1) {
            o.append(s, i, static_cast<std::size_t>(n));
            i += static_cast<std::size_t>(n);
            continue;
        }
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                o += buf;
            } else {
                o += static_cast<char>(c);
            }
        }
        ++i;
    }
    return o + "\"";
}

void JObj::key(const char* k) {
    if (!first_) s_ += ",";
    first_ = false;
    s_ += json_str(k) + ":";
}

JObj& JObj::str(const char* k, const std::string& v) {
    key(k);
    s_ += json_str(v);
    return *this;
}

JObj& JObj::num(const char* k, double v) {
    key(k);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    s_ += buf;
    return *this;
}

JObj& JObj::integer(const char* k, long long v) {
    key(k);
    s_ += std::to_string(v);
    return *this;
}

JObj& JObj::boolean(const char* k, bool v) {
    key(k);
    s_ += v ? "true" : "false";
    return *this;
}

JObj& JObj::raw(const char* k, const std::string& json) {
    key(k);
    s_ += json;
    return *this;
}

} // namespace pplg

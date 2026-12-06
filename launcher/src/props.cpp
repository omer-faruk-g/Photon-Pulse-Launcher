// props.cpp — basit .properties okuma/yazma.
#include "props.h"

namespace hl {
namespace {

// "key=value" / "key: value" satırından anahtar; yorum ya da boş satırsa boş dize.
std::string key_of(const std::string& line, std::size_t* valuePos) {
    std::size_t i = line.find_first_not_of(" \t");
    if (i == std::string::npos || line[i] == '#' || line[i] == '!') return {};
    const std::size_t sep = line.find_first_of("=:", i);
    if (sep == std::string::npos || sep == i) return {};
    std::size_t end = line.find_last_not_of(" \t", sep - 1);
    if (valuePos) {
        *valuePos = line.find_first_not_of(" \t", sep + 1);
        if (*valuePos == std::string::npos) *valuePos = line.size();
    }
    return line.substr(i, end - i + 1);
}

} // namespace

bool Props::load(const fs::path& p) {
    lines.clear();
    std::string text;
    if (!read_text(p, text)) return false;
    std::size_t s = 0;
    while (s < text.size()) {
        std::size_t e = text.find('\n', s);
        if (e == std::string::npos) e = text.size();
        std::string l = text.substr(s, e - s);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        lines.push_back(l);
        s = e + 1;
    }
    return true;
}

std::string Props::get(const std::string& key, const std::string& def) const {
    for (const auto& l : lines) {
        std::size_t v = 0;
        if (key_of(l, &v) == key) {
            std::string val = l.substr(v);
            while (!val.empty() && (val.back() == ' ' || val.back() == '\t')) val.pop_back();
            return val;
        }
    }
    return def;
}

void Props::set(const std::string& key, const std::string& value) {
    for (auto& l : lines)
        if (key_of(l, nullptr) == key) {
            l = key + "=" + value;
            return;
        }
    lines.push_back(key + "=" + value);
}

bool Props::save(const fs::path& p) const {
    std::string out;
    for (const auto& l : lines) out += l + "\n";
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    return write_text(p, out);
}

} // namespace hl

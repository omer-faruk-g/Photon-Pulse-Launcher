// viaproto.cpp — ViaFabricPlus settings.json içinde tek anahtarın metin düzeyinde düzenlenmesi.
// Değerler sabit listeden geldiği için kaçış gerekmez; dosyadaki diğer ayarlara dokunulmaz.
#include "viaproto.h"

namespace hl {
namespace {

constexpr const char* kKey = "\"selected-protocol-version\"";

fs::path settings_path(const fs::path& gameDir) { return gameDir / "config" / "viafabricplus" / "settings.json"; }

// Anahtardan sonraki string değerin [başlangıç, bitiş) aralığı (tırnaklar hariç); bulunamazsa false.
bool value_range(const std::string& s, std::size_t& b, std::size_t& e) {
    const std::size_t k = s.find(kKey);
    if (k == std::string::npos) return false;
    const std::size_t colon = s.find(':', k + std::char_traits<char>::length(kKey));
    if (colon == std::string::npos) return false;
    const std::size_t q = s.find('"', colon + 1);
    if (q == std::string::npos) return false;
    for (std::size_t i = q + 1; i < s.size(); ++i) {
        if (s[i] == '\\') {
            ++i;
            continue;
        }
        if (s[i] == '"') {
            b = q + 1;
            e = i;
            return true;
        }
    }
    return false;
}

} // namespace

bool via_installed(const fs::path& gameDir) {
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(gameDir / "mods", ec)) {
        const std::string n = U(f.path().filename());
        if (n.rfind("ViaFabricPlus-", 0) == 0 && n.size() > 4 && n.compare(n.size() - 4, 4, ".jar") == 0) return true;
    }
    return false;
}

std::string via_read(const fs::path& gameDir) {
    std::string s;
    std::size_t b = 0, e = 0;
    if (!read_text(settings_path(gameDir), s) || !value_range(s, b, e)) return "";
    return s.substr(b, e - b);
}

std::string via_patch(const std::string& json, const std::string& name) {
    std::size_t b = 0, e = 0;
    if (value_range(json, b, e)) return json.substr(0, b) + name + json.substr(e);
    const std::string entry = std::string(kKey) + ": \"" + name + "\"";
    const std::size_t open = json.find('{');
    if (open == std::string::npos) return "{\n  " + entry + "\n}\n";
    // Nesne boş mu? ('{' sonrası ilk boşluk dışı karakter '}')
    std::size_t i = open + 1;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\n' || json[i] == '\r' || json[i] == '\t')) ++i;
    const bool empty = i < json.size() && json[i] == '}';
    return json.substr(0, open + 1) + "\n  " + entry + (empty ? "\n" : ",") + json.substr(open + 1);
}

bool via_write(const fs::path& gameDir, const std::string& name, std::string& err) {
    const fs::path p = settings_path(gameDir);
    std::string s;
    read_text(p, s);  // yoksa boş: yeni dosya
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    if (!write_text(p, via_patch(s, name))) {
        err = U(p) + " yazılamadı";
        return false;
    }
    return true;
}

} // namespace hl

// i18n.cpp — bkz. i18n.h
#include "i18n.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <unordered_map>

#include "job.h"
#include "json.h"
#include "net.h"

namespace hl {

// Latin, Kiril ve Yunan alfabeli diller (yazı tipi aralıkları ui.cpp load_fonts ile uyumlu).
const Lang kLangs[] = {
    {"tr", "Türkçe"},     {"en", "English"},    {"de", "Deutsch"},   {"fr", "Français"},  {"es", "Español"},
    {"it", "Italiano"},   {"pt", "Português"},  {"nl", "Nederlands"}, {"pl", "Polski"},   {"cs", "Čeština"},
    {"ro", "Română"},     {"hu", "Magyar"},     {"sv", "Svenska"},   {"da", "Dansk"},     {"no", "Norsk"},
    {"fi", "Suomi"},      {"az", "Azərbaycan"}, {"id", "Indonesia"}, {"vi", "Tiếng Việt"}, {"ru", "Русский"},
    {"uk", "Українська"}, {"bg", "Български"},  {"sr", "Српски"},    {"kk", "Қазақ"},     {"el", "Ελληνικά"},
};
const int kLangCount = static_cast<int>(sizeof(kLangs) / sizeof(kLangs[0]));

namespace {

const char* const kSources[] = {
#include "i18n_strings.inc"
    nullptr};

std::string                                  g_lang = "tr";
std::map<std::string, std::string>           g_table;
std::unordered_map<std::string, std::string> g_cache;  // tam metin (## dahil) -> gösterilecek metin

// "%d", "%.1f", "%ld", "%s", "%%" gibi printf belirteçleri sırasıyla ("%100" gibi düz metin sayılmaz).
std::vector<std::string> specs(const std::string& s) {
    std::vector<std::string> v;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') continue;
        std::size_t j = i + 1;
        while (j < s.size() && s[j] != 0 && std::strchr("-+ #0123456789.lh", s[j])) ++j;
        if (j < s.size() && s[j] != 0 && (std::strchr("diouxXfFeEgGsScp", s[j]) || (s[j] == '%' && j == i + 1))) {
            v.push_back(s.substr(i, j - i + 1));
            i = j;
        }
    }
    return v;
}

// Kaynak büyük harfle başlıyorsa çevirinin ilk harfi de büyük olsun (toplu çeviride küçük harf dönebiliyor).
// ASCII, Latin-1, Yunan ve Kiril küçük harfleri.
std::string cap_first(std::string t) {
    if (t.empty()) return t;
    const unsigned char c0 = static_cast<unsigned char>(t[0]);
    if (c0 >= 'a' && c0 <= 'z') {
        t[0] = static_cast<char>(c0 - 32);
        return t;
    }
    if (t.size() < 2 || (c0 & 0xE0) != 0xC0) return t;
    unsigned cp = ((c0 & 0x1Fu) << 6) | (static_cast<unsigned char>(t[1]) & 0x3Fu), up = cp;
    if ((cp >= 0xE0 && cp <= 0xFE && cp != 0xF7) || (cp >= 0x3B1 && cp <= 0x3C9 && cp != 0x3C2) || (cp >= 0x430 && cp <= 0x44F))
        up = cp - 0x20;
    else if (cp >= 0x450 && cp <= 0x45F)
        up = cp - 0x50;
    if (up == cp) return t;
    t[0] = static_cast<char>(0xC0 | (up >> 6));
    t[1] = static_cast<char>(0x80 | (up & 0x3F));
    return t;
}

bool starts_upper(const std::string& s) {
    if (s.empty()) return false;
    const unsigned char c = static_cast<unsigned char>(s[0]);
    if (c >= 'A' && c <= 'Z') return true;
    // Türkçe büyük harfler: Ç Ö Ü (Latin-1), Ğ İ Ş (Latin Genişletilmiş-A)
    return s.size() >= 2 && ((c == 0xC3 && s[1] != 0 && std::strchr("\x87\x96\x9c", s[1])) ||
                             (c == 0xC4 && (s[1] == '\x9e' || s[1] == '\xb0')) || (c == 0xC5 && s[1] == '\x9e'));
}

// Bağlamsız yanlış çevrilen kısa metinler: çeviriye parantez içinde bağlam eklenir, dönüşte parantez atılır.
const char* const kContext[][2] = {
    {"Modlar", "Modlar (Minecraft modları)"},
    {"Açık", "Açık (ayar etkin)"},
    {"Kapalı", "Kapalı (ayar devre dışı)"},
    {"Oyuncu", "Oyuncu (oyuncu adı)"},
    {"Hesaplar", "Hesaplar (kullanıcı hesapları)"},
    {"Tür", "Tür (hesap türü)"},
    {"Kare üretimi", "Kare üretimi (FPS için ara kare oluşturma)"},
    {"Yıldızları kapat", "Yıldızları kapat (gece gökyüzü)"},
    {"Oyna", "Oyna (oyunu başlat)"},
    {"Etkin", "Etkin (seçili hesap)"},
    {"Seç", "Seç (hesabı seç)"},
    {"Sil", "Sil (hesabı sil)"},
};
std::string with_context(const std::string& s) {
    for (const auto& c : kContext)
        if (s == c[0]) return c[1];
    return s;
}
std::string drop_context(const std::string& src, std::string t) {
    if (with_context(src) == src) return t;
    std::size_t k = t.find(" (");
    if (k == std::string::npos) k = t.find('(');
    if (k != std::string::npos) t.erase(k);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}

void put_u32(std::string& o, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) o += static_cast<char>((v >> (8 * i)) & 0xFF);
}
bool get_u32(const std::string& s, std::size_t& at, std::uint32_t& v) {
    if (at + 4 > s.size()) return false;
    v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
    at += 4;
    return true;
}

// Tek istek: satırlar '\n' ile birleştirilir; dönüşte aynı sayıda satır beklenir.
bool translate_batch(const std::string& lang, const std::vector<std::string>& in, std::vector<std::string>& out,
                     std::string& err) {
    std::string q;
    for (std::size_t i = 0; i < in.size(); ++i) q += (i ? "\n" : "") + in[i];
    const HttpResult r = http_get("https://translate.googleapis.com/translate_a/single?client=gtx&sl=tr&tl=" + lang +
                                  "&dt=t&q=" + url_encode(q));
    if (!r.ok()) {
        err = "Çeviri hizmeti: " + (r.err.empty() ? std::string("bağlantı kurulamadı") : r.err);
        return false;
    }
    Json j;
    if (!json_parse(r.body, j, &err) || j[std::size_t(0)].type != Json::Arr) {
        err = "Çeviri hizmeti: geçersiz yanıt";
        return false;
    }
    std::string all;
    for (const Json& seg : j[std::size_t(0)].a) all += seg[std::size_t(0)].str();
    out.clear();
    std::size_t s = 0;
    for (std::size_t i = 0; i <= all.size(); ++i)
        if (i == all.size() || all[i] == '\n') {
            std::string line = all.substr(s, i - s);
            while (!line.empty() && (line.back() == ' ' || line.back() == '\r')) line.pop_back();
            out.push_back(line);
            s = i + 1;
        }
    return true;
}

} // namespace

const char* T(const char* tr) {
    if (g_table.empty() || !tr) return tr;
    auto c = g_cache.find(tr);
    if (c != g_cache.end()) return c->second.c_str();
    const char* hash = std::strstr(tr, "##");
    const std::string key = hash ? std::string(tr, static_cast<std::size_t>(hash - tr)) : std::string(tr);
    auto t = g_table.find(key);
    std::string out = (t == g_table.end() || t->second.empty()) ? key : t->second;
    if (hash) out += hash;
    return g_cache.emplace(tr, std::move(out)).first->second.c_str();  // düğüm tabanlı: işaretçi kararlı
}

std::string Ts(const std::string& tr) { return T(tr.c_str()); }

std::vector<std::string> i18n_sources() {
    std::vector<std::string> v;
    for (const char* const* p = kSources; *p; ++p)
        if (**p) v.emplace_back(*p);
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

const std::string& i18n_lang() { return g_lang; }

void i18n_set(const std::string& lang, std::map<std::string, std::string> table) {
    g_lang = lang;
    g_table = lang == "tr" ? std::map<std::string, std::string>{} : std::move(table);
    g_cache.clear();
}

fs::path i18n_path(const std::string& homeGameDir, const std::string& lang) {
    return P(homeGameDir) / "hybridengine" / "language" / (lang + ".bin");
}

// Biçim: "PPLL" + 1 (sürüm) + u32 adet + adet x (u32 uzunluk + kaynak, u32 uzunluk + çeviri). Küçük-uçlu.
bool i18n_load(const fs::path& p, std::map<std::string, std::string>& table) {
    table.clear();
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (s.size() < 9 || s.compare(0, 4, "PPLL") != 0 || s[4] != 1) return false;
    std::size_t at = 5;
    std::uint32_t n = 0;
    if (!get_u32(s, at, n) || n > 100000) return false;
    for (std::uint32_t i = 0; i < n; ++i) {
        std::uint32_t a = 0, b = 0;
        if (!get_u32(s, at, a) || at + a > s.size()) return false;
        std::string k = s.substr(at, a);
        at += a;
        if (!get_u32(s, at, b) || at + b > s.size()) return false;
        table[k] = s.substr(at, b);
        at += b;
    }
    return true;
}

bool i18n_save(const fs::path& p, const std::map<std::string, std::string>& table) {
    std::string o = "PPLL";
    o += static_cast<char>(1);
    put_u32(o, static_cast<std::uint32_t>(table.size()));
    for (const auto& [k, v] : table) {
        put_u32(o, static_cast<std::uint32_t>(k.size()));
        o += k;
        put_u32(o, static_cast<std::uint32_t>(v.size()));
        o += v;
    }
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    return write_text(p, o);
}

int i18n_missing(const std::map<std::string, std::string>& table) {
    int n = 0;
    for (const auto& s : i18n_sources()) n += table.count(s) == 0;
    return n;
}

bool i18n_translate(const std::string& lang, const std::vector<std::string>& src, std::map<std::string, std::string>& table,
                    Job& job, std::string& err) {
    std::vector<std::string> todo;
    for (const auto& s : src)
        if (!table.count(s) && s.find('\n') == std::string::npos) todo.push_back(s);
    job.total = static_cast<int>(todo.size());
    job.done = 0;
    job.stage(std::to_string(todo.size()) + " metin çevriliyor");
    std::size_t i = 0;
    while (i < todo.size()) {
        if (job.cancel) {
            err = "İptal edildi";
            return false;
        }
        std::vector<std::string> batch;
        std::size_t len = 0;
        while (i < todo.size() && batch.size() < 40 && len + todo[i].size() < 1500) len += todo[i].size() + 1, batch.push_back(todo[i++]);
        if (batch.empty()) batch.push_back(todo[i++]);
        std::vector<std::string> out, query;
        for (const auto& b : batch) query.push_back(with_context(b));
        if (!translate_batch(lang, query, out, err)) return false;
        if (out.size() != batch.size()) {  // satır sayısı tutmadı: tek tek
            out.clear();
            for (const auto& b : query) {
                std::vector<std::string> one;
                if (!translate_batch(lang, {b}, one, err)) return false;
                std::string joined;
                for (const auto& l : one) joined += (joined.empty() ? "" : " ") + l;
                out.push_back(joined);
            }
        }
        for (std::size_t k = 0; k < batch.size(); ++k) {
            // Biçim belirteçleri bozulduysa kaynak metin kalır (printf güvenliği).
            const std::string o = drop_context(batch[k], out[k]);
            std::string t = starts_upper(batch[k]) ? cap_first(o) : o;
            table[batch[k]] = (!t.empty() && specs(t) == specs(batch[k])) ? t : batch[k];
        }
        job.done = static_cast<int>(i);
    }
    return true;
}

} // namespace hl

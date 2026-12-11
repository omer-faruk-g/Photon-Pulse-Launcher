// skinlib.cpp — bkz. skinlib.h. Ağ yok; birim testi: tests/skinlib_test.cpp.
#include "skinlib.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

#include "json.h"
#include "sha256.h"

namespace hl {

// ---- base64 ----
static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64_decode(const std::string& in) {
    std::string out;
    out.reserve(in.size() * 3 / 4);
    unsigned acc = 0;
    int bits = 0;
    for (unsigned char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+' || c == '-') v = 62;
        else if (c == '/' || c == '_') v = 63;
        else continue;  // '=', boşluk, satır sonu
        acc = (acc << 6) | static_cast<unsigned>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((acc >> bits) & 0xFF);
        }
    }
    return out;
}

std::string base64_encode(const std::string& in) {
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const unsigned n = (static_cast<unsigned char>(in[i]) << 16) | (static_cast<unsigned char>(in[i + 1]) << 8) |
                           static_cast<unsigned char>(in[i + 2]);
        out += kB64[n >> 18], out += kB64[(n >> 12) & 63], out += kB64[(n >> 6) & 63], out += kB64[n & 63];
    }
    if (i < in.size()) {
        unsigned n = static_cast<unsigned char>(in[i]) << 16;
        if (i + 1 < in.size()) n |= static_cast<unsigned char>(in[i + 1]) << 8;
        out += kB64[n >> 18], out += kB64[(n >> 12) & 63];
        out += i + 1 < in.size() ? kB64[(n >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

std::string mojang_texture_url(const std::string& url) {
    std::string rest;
    for (const char* pre : {"https://textures.minecraft.net/texture/", "http://textures.minecraft.net/texture/"})
        if (url.rfind(pre, 0) == 0) rest = url.substr(std::strlen(pre));
    if (rest.empty() || rest.size() > 128) return "";
    for (char c : rest)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return "";
    return "https://textures.minecraft.net/texture/" + rest;
}

std::string multipart_body(const std::vector<std::pair<std::string, std::string>>& fields, const std::string& fileField,
                           const std::string& fileName, const std::string& fileBytes, const std::string& boundary) {
    std::string b;
    for (const auto& [k, v] : fields)
        b += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + k + "\"\r\n\r\n" + v + "\r\n";
    b += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + fileField + "\"; filename=\"" + fileName +
         "\"\r\nContent-Type: image/png\r\n\r\n";
    b += fileBytes;
    b += "\r\n--" + boundary + "--\r\n";
    return b;
}

bool parse_textures_value(const std::string& b64, TexInfo& out, std::string& err) {
    Json j;
    if (!json_parse(base64_decode(b64), j, &err)) return err = "textures özelliği çözülemedi: " + err, false;
    const Json& t = j["textures"];
    out = TexInfo{};
    out.skinUrl = mojang_texture_url(t["SKIN"]["url"].str());
    out.capeUrl = mojang_texture_url(t["CAPE"]["url"].str());
    out.slim = t["SKIN"]["metadata"]["model"].str() == "slim";
    if (out.skinUrl.empty()) return err = "Bu oyuncunun özel skini yok (varsayılan skin)", false;
    return true;
}

bool parse_session_profile(const std::string& body, std::string& value, std::string& signature, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return false;
    for (const Json& p : j["properties"].a)
        if (p["name"].str() == "textures") {
            value = p["value"].str();
            signature = p["signature"].str();
            return !value.empty() || (err = "textures boş", false);
        }
    return err = "Profilde textures özelliği yok", false;
}

// ---- İmzalı doku ----
std::string signed_to_json(const SignedTexture& t) {
    return "{\n  \"value\": \"" + json_escape(t.value) + "\",\n  \"signature\": \"" + json_escape(t.signature) +
           "\",\n  \"url\": \"" + json_escape(t.url) + "\",\n  \"source\": \"" + json_escape(t.source) +
           "\",\n  \"variant\": \"" + (t.slim ? "slim" : "classic") + "\"\n}\n";
}

bool signed_from_json(const std::string& text, SignedTexture& t) {
    Json j;
    if (!json_parse(text, j)) return false;
    t.value = j["value"].str(), t.signature = j["signature"].str(), t.url = mojang_texture_url(j["url"].str());
    t.source = j["source"].str("mineskin"), t.slim = j["variant"].str() == "slim";
    return t.valid();
}

bool parse_mineskin_response(int status, const std::string& body, SignedTexture& out, int& retryMs, std::string& err) {
    retryMs = 0;
    Json j;
    const bool parsed = json_parse(body, j);
    if (status == 429) {
        const double rel = parsed ? j["rateLimit"]["next"]["relative"].num(-1) : -1;
        retryMs = rel >= 0 ? static_cast<int>(rel) : 2000;
        if (retryMs < 500) retryMs = 500;
        err = "MineSkin hız sınırı (HTTP 429)";
        return false;
    }
    if (!parsed) return err = "MineSkin yanıtı okunamadı (HTTP " + std::to_string(status) + ")", false;
    if (status < 200 || status >= 300 || (j.has("success") && j["success"].type == Json::Bool && !j["success"].b)) {
        std::string msg;
        for (const Json& e : j["errors"].a) msg += (msg.empty() ? "" : "; ") + e["message"].str(e["code"].str());
        if (msg.empty()) msg = j["error"].str(j["message"].str());
        return err = "MineSkin hatası (HTTP " + std::to_string(status) + ")" + (msg.empty() ? "" : ": " + msg), false;
    }
    const Json& s = j["skin"];
    out = SignedTexture{};
    out.value = s["texture"]["data"]["value"].str();
    out.signature = s["texture"]["data"]["signature"].str();
    out.url = mojang_texture_url(s["texture"]["url"]["skin"].str());
    out.slim = s["variant"].str() == "slim";
    out.source = "mineskin";
    if (!out.valid()) return err = "MineSkin yanıtında imzalı doku yok", false;
    return true;
}

bool parse_msa_profile(const std::string& body, std::string& skinUrl, bool& slim, std::vector<MsCape>& capes,
                       std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return false;
    skinUrl.clear(), slim = false, capes.clear();
    for (const Json& s : j["skins"].a)
        if (s["state"].str() == "ACTIVE") skinUrl = mojang_texture_url(s["url"].str()), slim = s["variant"].str() == "SLIM";
    for (const Json& c : j["capes"].a) {
        MsCape m;
        m.id = c["id"].str(), m.alias = c["alias"].str(c["id"].str()), m.url = mojang_texture_url(c["url"].str());
        m.active = c["state"].str() == "ACTIVE";
        if (!m.id.empty()) capes.push_back(m);
    }
    return true;
}

// ---- Kütüphane ----
std::string sha256_bytes(const std::string& data) {
    Sha256 h;
    h.update(data.data(), data.size());
    return h.hex();
}

fs::path skins_dir(const std::string& mcDir) { return P(mcDir) / "photonpulse" / "skins"; }

static bool load_index(const std::string& mcDir, Json& j) {
    std::string text;
    return read_text(skins_dir(mcDir) / "index.json", text) && json_parse(text, j) && j.type == Json::Obj;
}

static bool save_index(const std::string& mcDir, const Json& j) {
    std::string s = "{\n";
    bool first = true;
    for (const auto& [sha, e] : j.o) {
        s += std::string(first ? "" : ",\n") + "  \"" + json_escape(sha) + "\": {\"label\": \"" + json_escape(e["label"].str()) +
             "\", \"t\": " + std::to_string(static_cast<long long>(e["t"].num())) + "}";
        first = false;
    }
    return write_text(skins_dir(mcDir) / "index.json", s + "\n}\n");
}

static bool is_sha(const std::string& s) {
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::vector<SkinItem> skin_library(const std::string& mcDir) {
    std::vector<std::pair<double, SkinItem>> items;
    Json idx;
    load_index(mcDir, idx);
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(skins_dir(mcDir), ec)) {
        const fs::path p = e.path();
        if (p.extension() != ".png") continue;
        const std::string sha = U(p.stem());
        if (!is_sha(sha)) continue;
        SkinItem it;
        it.sha256 = sha, it.png = p;
        it.label = idx[sha.c_str()]["label"].str(sha.substr(0, 8));
        SignedTexture t;
        it.signedReady = signed_load(mcDir, sha, t);
        items.push_back({idx[sha.c_str()]["t"].num(), it});
    }
    std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second.sha256 < b.second.sha256;
    });
    std::vector<SkinItem> out;
    for (auto& [t, it] : items) out.push_back(std::move(it));
    return out;
}

bool skin_store(const std::string& mcDir, const std::string& png, const std::string& label, std::string& sha, std::string& err) {
    sha = sha256_bytes(png);
    std::error_code ec;
    fs::create_directories(skins_dir(mcDir), ec);
    const fs::path p = skins_dir(mcDir) / (sha + ".png");
    if (!fs::exists(p, ec) && !write_text(p, png)) return err = "Skin önbelleğe yazılamadı: " + U(p), false;
    Json idx;
    if (!load_index(mcDir, idx)) idx = Json{}, idx.type = Json::Obj;
    Json e;
    e.type = Json::Obj;
    Json l, t;
    l.type = Json::Str, l.s = label.empty() ? idx[sha.c_str()]["label"].str(sha.substr(0, 8)) : label;
    t.type = Json::Num, t.n = static_cast<double>(std::time(nullptr));
    e.o["label"] = l, e.o["t"] = t;
    idx.o[sha] = e;
    if (!save_index(mcDir, idx)) return err = "Skin dizini yazılamadı", false;
    return true;
}

bool skin_remove(const std::string& mcDir, const std::string& sha) {
    if (!is_sha(sha)) return false;
    std::error_code ec;
    fs::remove(skins_dir(mcDir) / (sha + ".png"), ec);
    fs::remove(skins_dir(mcDir) / (sha + ".signed.json"), ec);
    Json idx;
    if (load_index(mcDir, idx)) idx.o.erase(sha), save_index(mcDir, idx);
    return true;
}

bool signed_load(const std::string& mcDir, const std::string& sha, SignedTexture& t) {
    std::string text;
    return is_sha(sha) && read_text(skins_dir(mcDir) / (sha + ".signed.json"), text) && signed_from_json(text, t);
}

bool signed_save(const std::string& mcDir, const std::string& sha, const SignedTexture& t) {
    if (!is_sha(sha) || !t.valid()) return false;
    std::error_code ec;
    fs::create_directories(skins_dir(mcDir), ec);
    return write_text(skins_dir(mcDir) / (sha + ".signed.json"), signed_to_json(t));
}

// ---- PPL pelerinleri ----
namespace {
struct CapeStyle {
    const char*   key;
    const char*   name;
    std::uint32_t base, accent, edge;
    int           pattern;  // 0 nabız çizgisi, 1 şerit, 2 çapraz, 3 yıldız, 4 çerçeve
};
const CapeStyle kCapes[] = {
    {"photon", "Photon Nabız", 0x0B1630FF, 0x39C6FFFF, 0x16305CFF, 0},
    {"zumrut", "Zümrüt Şerit", 0x0B3B2AFF, 0x3FE0A0FF, 0x0F5A40FF, 1},
    {"yakut", "Yakut Çapraz", 0x3A0B14FF, 0xFF4D6AFF, 0x5A1220FF, 2},
    {"gece", "Gece Yıldızı", 0x170F2EFF, 0xC9A6FFFF, 0x2A1C52FF, 3},
    {"obsidyen", "Obsidyen Çerçeve", 0x0E0E12FF, 0x8A93A6FF, 0x1C1C24FF, 4},
};
constexpr int kCapeN = static_cast<int>(sizeof(kCapes) / sizeof(kCapes[0]));

std::uint32_t mix(std::uint32_t a, std::uint32_t b, float t) {
    auto ch = [&](int s) {
        const float x = ((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t;
        return static_cast<std::uint32_t>(std::clamp(x, 0.f, 255.f)) << s;
    };
    return ch(24) | ch(16) | ch(8) | 0xFF;
}

// Pelerin dış yüzünde (10x16) desen rengi.
std::uint32_t cape_pattern(const CapeStyle& c, int x, int y) {
    const std::uint32_t grad = mix(c.base, c.edge, y / 15.f * 0.6f);
    switch (c.pattern) {
    case 0: {  // ortada yatay nabız dalgası (özgün): sütunlar arası dikey bağlantılarla sürekli çizgi
        static const int wave[10] = {9, 9, 9, 7, 3, 13, 6, 9, 9, 9};
        int lo = wave[x], hi = wave[x];
        if (x > 0) lo = std::min(lo, wave[x - 1]), hi = std::max(hi, wave[x - 1]);
        if (y >= lo && y <= hi) return c.accent;
        if (y == lo - 1 || y == hi + 1) return mix(grad, c.accent, 0.25f);
        return grad;
    }
    case 1: return (x == 4 || x == 5) ? c.accent : (x == 3 || x == 6) ? mix(grad, c.accent, 0.3f) : grad;
    case 2: return ((x + y) % 6 == 0 || (x - y + 60) % 6 == 0) ? mix(grad, c.accent, 0.8f) : grad;
    case 3: {
        static const int stars[][2] = {{2, 2}, {7, 3}, {4, 6}, {1, 9}, {8, 9}, {5, 12}, {2, 14}, {7, 14}};
        for (const auto& s : stars)
            if (s[0] == x && s[1] == y) return c.accent;
        return grad;
    }
    default: return (x == 0 || x == 9 || y == 0 || y == 15) ? c.accent : (x == 1 || x == 8 || y == 1 || y == 14) ? c.edge : grad;
    }
}

void put(std::uint8_t* px, int x, int y, std::uint32_t c) {
    std::uint8_t* p = px + (y * kCapeW + x) * 4;
    p[0] = c >> 24, p[1] = (c >> 16) & 255, p[2] = (c >> 8) & 255, p[3] = c & 255;
}
} // namespace

int         ppl_cape_count() { return kCapeN; }
const char* ppl_cape_key(int i) { return i >= 0 && i < kCapeN ? kCapes[i].key : ""; }
const char* ppl_cape_name(int i) { return i >= 0 && i < kCapeN ? kCapes[i].name : ""; }

int ppl_cape_index(const std::string& capeId) {
    if (capeId.rfind("ppl:", 0) != 0) return -1;
    for (int i = 0; i < kCapeN; ++i)
        if (capeId.substr(4) == kCapes[i].key) return i;
    return -1;
}

// Vanilla pelerin yerleşimi (kutu u=0 v=0, 10x16x1): dış yüz (1,1), iç yüz (12,1), yanlar (0,1) ve (11,1),
// üst (1,0), alt (11,0). Elytra bölgesi (22,0)-(46,22) aynı desenle doldurulur.
void ppl_cape_pixels(int i, std::uint8_t out[kCapeW * kCapeH * 4]) {
    std::memset(out, 0, static_cast<std::size_t>(kCapeW) * kCapeH * 4);
    const CapeStyle& c = kCapes[std::clamp(i, 0, kCapeN - 1)];
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 10; ++x) {
            put(out, 1 + x, 1 + y, cape_pattern(c, x, y));
            put(out, 12 + x, 1 + y, mix(c.base, 0x000000FF, 0.35f));
        }
    for (int y = 0; y < 16; ++y) put(out, 0, 1 + y, c.edge), put(out, 11, 1 + y, c.edge);
    for (int x = 0; x < 10; ++x) put(out, 1 + x, 0, c.edge), put(out, 11 + x, 0, c.edge);
    for (int y = 0; y < 22; ++y)
        for (int x = 22; x < 46; ++x) put(out, x, y, cape_pattern(c, (x - 22) % 10, y % 16));
}

std::string look_properties(const LookFile& f) {
    std::string s = "# Photon Pulse Launcher - Gorunum (launcher yazar; elle degistirme)\n";
    s += std::string("cape=") + (f.cape ? "true" : "false") + "\n";
    s += "skinUrl=" + mojang_texture_url(f.skinUrl) + "\n";
    s += "model=" + std::string(f.model == "slim" ? "slim" : "classic") + "\n";
    s += std::string("srBridge=") + (f.srBridge ? "true" : "false") + "\n";
    s += "hub=" + std::string(f.hub.rfind("https://", 0) == 0 && f.hub.find_first_of(" \r\n\\") == std::string::npos ? f.hub : "") + "\n";
    return s;
}

} // namespace hl

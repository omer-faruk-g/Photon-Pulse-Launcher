// launch.cpp — bkz. launch.h. Sürüm JSON'u hem resmi ("value") hem TLauncher ("values") biçimini destekler.
#include "launch.h"
#include "perf_args.h"

#include <algorithm>
#include <initializer_list>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "json.h"
#include "props.h"
#include "secure.h"
#include "versions.h"
#include "engine_inst.h"

namespace hl {
namespace {

// ---- MD5 (RFC 1321): yalnızca çevrimdışı UUID için ----
struct Md5 {
    std::uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    static std::uint32_t rotl(std::uint32_t x, int c) { return (x << c) | (x >> (32 - c)); }
    void block(const unsigned char* p) {
        static const std::uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        static const int R[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
        std::uint32_t m[16];
        for (int i = 0; i < 16; ++i)
            m[i] = p[i * 4] | (p[i * 4 + 1] << 8) | (p[i * 4 + 2] << 16) | (static_cast<std::uint32_t>(p[i * 4 + 3]) << 24);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; ++i) {
            std::uint32_t f;
            int g;
            if (i < 16) f = (b & c) | (~b & d), g = i;
            else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) & 15;
            else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) & 15;
            else f = c ^ (b | ~d), g = (7 * i) & 15;
            const std::uint32_t t = d;
            d = c;
            c = b;
            b = b + rotl(a + f + K[i] + m[g], R[(i / 16) * 4 + (i & 3)]);
            a = t;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d;
    }
    void digest(const std::string& s, unsigned char out[16]) {
        std::string d = s;
        const std::uint64_t bits = static_cast<std::uint64_t>(s.size()) * 8;
        d += static_cast<char>(0x80);
        while (d.size() % 64 != 56) d += '\0';
        for (int i = 0; i < 8; ++i) d += static_cast<char>((bits >> (8 * i)) & 0xFF);
        for (std::size_t i = 0; i < d.size(); i += 64) block(reinterpret_cast<const unsigned char*>(d.data() + i));
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) out[i * 4 + j] = static_cast<unsigned char>(h[i] >> (8 * j));
    }
};

const char* os_name() { return mojang_os_name(host_os()); }

std::string substitute(const std::string& in, const std::map<std::string, std::string>& vars) {
    std::string out;
    for (std::size_t i = 0; i < in.size();) {
        if (in[i] == '$' && i + 1 < in.size() && in[i + 1] == '{') {
            const std::size_t e = in.find('}', i);
            if (e != std::string::npos) {
                auto it = vars.find(in.substr(i + 2, e - i - 2));
                out += it != vars.end() ? it->second : "";
                i = e + 1;
                continue;
            }
        }
        out += in[i++];
    }
    return out;
}

// Resmi biçim: "value" (metin ya da dizi); TLauncher: "values". Düz metin girdileri de olabilir.
void add_args(const Json& list, const std::map<std::string, std::string>& vars, std::vector<std::string>& out) {
    for (const Json& e : list.a) {
        if (e.type == Json::Str) {
            out.push_back(substitute(e.s, vars));
            continue;
        }
        if (!rules_allow(e["rules"])) continue;
        const Json& v = e.has("values") ? e["values"] : e["value"];
        if (v.type == Json::Str) out.push_back(substitute(v.s, vars));
        for (const Json& x : v.a)
            if (x.type == Json::Str) out.push_back(substitute(x.s, vars));
    }
}

std::string env_or_empty(const char* name) {
#ifdef _WIN32
    const std::wstring w(name, name + std::strlen(name));
    const wchar_t* v = _wgetenv(w.c_str());
    return v ? U(fs::path(v)) : std::string();
#else
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
#endif
}

std::string default_mc_dir() { return U(default_mc_dir_for(host_os(), env_or_empty)); }

// Kurulum profili: launcher.json'daki java (kurulumda yazılır). Diğer profiller: sürümün istediği Mojang Java'sı.
std::string find_java(const Config& c, const LaunchTarget& t, const std::string& component) {
    std::error_code ec;
    if (t.home && !c.java.empty() && fs::exists(P(c.java), ec)) return c.java;
    const std::string rt = runtime_java(P(c.mcDir), component);
    if (!rt.empty()) return rt;
    if (!t.home && !c.java.empty() && fs::exists(P(c.java), ec)) return c.java;
    return is_windows() ? "javaw" : "java";  // PATH (Windows'ta CreateProcess PATH'te arar)
}

// Profil JSON'unu okur; inheritsFrom varsa üst sürümle birleştirir (kütüphaneler: önce alt; argümanlar: üst + alt).
bool load_profile(const fs::path& mc, const std::string& id, Json& out, std::string& jarId, std::string& err) {
    std::string text;
    const fs::path f = mc / "versions" / id / (id + ".json");
    if (!read_text(f, text)) {
        err = "Surum dosyasi okunamadi: " + U(f);
        return false;
    }
    if (!json_parse(text, out, &err)) return false;
    jarId = id;
    if (!out.has("inheritsFrom")) return true;
    Json parent;
    std::string pj;
    if (!load_profile(mc, out["inheritsFrom"].str(), parent, pj, err)) return false;
    jarId = pj;
    Json merged = parent;
    for (const auto& [k, v] : out.o) {
        if (k == "libraries" || k == "arguments" || k == "inheritsFrom") continue;
        merged.o[k] = v;
    }
    Json libs;
    libs.type = Json::Arr;
    for (const Json& l : out["libraries"].a) libs.a.push_back(l);
    for (const Json& l : parent["libraries"].a) libs.a.push_back(l);
    merged.o["libraries"] = libs;
    for (const char* kind : {"jvm", "game"}) {
        const Json& add = out["arguments"][kind];
        if (add.type != Json::Arr) continue;
        Json& dst = merged.o["arguments"].o[kind];
        merged.o["arguments"].type = Json::Obj;
        if (dst.type != Json::Arr) dst.type = Json::Arr;
        for (const Json& x : add.a) dst.a.push_back(x);
    }
    out = merged;
    return true;
}

} // namespace

// Kural listesi: yoksa/boşsa izinli. Özellik (features) isteyen kurallar hiçbir zaman eşleşmez (demo, çözünürlük,
// hızlı oyun kapalı). os.arch "x86" 64 bit sistemde eşleşmez.
bool rules_allow(const Json& rules) {
    if (rules.type != Json::Arr || rules.a.empty()) return true;
    bool allow = false;
    for (const Json& r : rules.a) {
        bool match = true;
        const Json& os = r["os"];
        if (os.has("name") && os["name"].str() != os_name()) match = false;
        if (os.has("arch") && os["arch"].str() == "x86") match = false;
        if (r.has("features")) match = false;
        if (match) allow = r["action"].str() == "allow";
    }
    return allow;
}

std::string lib_key(const std::string& name) {
    const std::size_t a = name.find(':'), b = a == std::string::npos ? a : name.find(':', a + 1);
    if (b == std::string::npos) return name;
    const std::size_t c = name.find(':', b + 1);
    return name.substr(0, b) + (c == std::string::npos ? std::string() : name.substr(c));
}

// "grup:ad:sürüm[:sınıflandırıcı]" -> grup/yolu/ad/sürüm/ad-sürüm[-sınıflandırıcı].jar
std::string maven_path(const std::string& name) {
    std::string parts[4];
    int n = 0;
    std::size_t s = 0;
    for (std::size_t i = 0; i <= name.size() && n < 4; ++i)
        if (i == name.size() || name[i] == ':') parts[n++] = name.substr(s, i - s), s = i + 1;
    if (n < 3) return {};
    std::string g = parts[0];
    for (char& c : g)
        if (c == '.') c = '/';
    std::string file = parts[1] + "-" + parts[2] + (n == 4 ? "-" + parts[3] : "") + ".jar";
    return g + "/" + parts[1] + "/" + parts[2] + "/" + file;
}

fs::path config_path() { return config_dir_for(host_os(), exe_dir(), data_dir()) / "launcher.json"; }

const char* mojang_os_name(HostOs os) {
    return os == HostOs::Windows ? "windows" : os == HostOs::MacOS ? "osx" : "linux";
}

bool native_lib_skipped(const std::string& name, HostOs os, const std::string& arch) {
    if (os == HostOs::Windows)  // 64 bit x86 dışı yerel kütüphaneler
        return name.find("natives-windows-arm64") != std::string::npos || name.find("natives-windows-x86") != std::string::npos;
    if (os == HostOs::MacOS) {
        // 1.21.x her iki mac yerel paketini de listeler; yalnızca makinenin mimarisine uyan sınıf yoluna girer.
        const bool armPkg = name.find("natives-macos-arm64") != std::string::npos;
        const bool macPkg = name.find("natives-macos") != std::string::npos || name.find("natives-osx") != std::string::npos;
        if (!macPkg) return false;
        return arch == "arm64" ? !armPkg : armPkg;
    }
    return false;
}

bool valid_username(const std::string& n) {
    if (n.size() < 3 || n.size() > 16) return false;
    for (char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}

int suggested_xmx_mb(long long totalMb) {
    if (totalMb <= 0) return 4096;
    if (totalMb < 6 * 1024) return 2048;   // 4 GB'lık sistem: işletim sistemine yer kalsın
    if (totalMb < 10 * 1024) return 3072;  // 8 GB
    if (totalMb < 20 * 1024) return 4096;  // 16 GB
    return 6144;                           // 32 GB ve üstü: daha fazlası çöp toplayıcıyı yavaşlatır
}

bool config_load(Config& c, std::string& err) {
    c = Config{};
    c.mcDir   = default_mc_dir();
    c.gameDir = U(P(c.mcDir) / "versions" / c.versionId);
    c.homeGameDir = c.gameDir;
    std::string text;
    if (!read_text(config_path(), text)) {
        err = "launcher.json yok, varsayilanlar kullaniliyor";
        category_migrate(c);
        category_apply(c, c.activeCategory, false);  // kayıtlı kategori değerleri geçerli
        return false;
    }
    Json j;
    if (!json_parse(text, j, &err)) return false;
    c.mcDir     = j["mcDir"].str(c.mcDir);
    c.versionId = j["versionId"].str(c.versionId);
    c.homeGameDir = j["gameDir"].str(U(P(c.mcDir) / "versions" / c.versionId));
    c.gameDir     = c.homeGameDir;
    c.java      = j["java"].str();
    c.username  = j["username"].str(c.username);
    c.skinModel = j["skinModel"].str("classic") == "slim" ? "slim" : "classic";
    c.xmxMb     = static_cast<int>(j["xmxMb"].num(c.xmxMb));
    if (c.xmxMb < 1024) c.xmxMb = 1024;
    c.gameWidth  = static_cast<int>(j["gameWidth"].num(c.gameWidth));
    c.gameHeight = static_cast<int>(j["gameHeight"].num(c.gameHeight));
    if (c.gameWidth < 320 || c.gameHeight < 240 || c.gameWidth > 16384 || c.gameHeight > 16384)
        c.gameWidth = 1280, c.gameHeight = 720;
    const Json& bench = j["benchmarkSkyOnly"];
    c.benchSkyOnly = bench.type == Json::Bool && bench.b;  // yalnızca açık true; başka her değer kapalı
    c.selMc      = j["selMc"].str();
    c.selLoader  = normalize_loader(j["selLoader"].str("fabric"));
    c.autoVersion = !(j["autoVersion"].type == Json::Bool && !j["autoVersion"].b);
    c.msClientId = j["msClientId"].str();
    c.cfApiKey = j["cfApiKey"].str();
    c.language   = j["language"].str("tr");
    const Json& vt = j["askVirusTotal"];
    c.askVirusTotal = !(vt.type == Json::Bool && !vt.b);  // yalnızca açık false kapatır
    // v5.1 göç: "theme" anahtarı yoksa dosya v5.1 öncesidir. Eski varsayılan "photon" adaçayına çevrilirdi; v6.3'te
    // varsayılan Aurora'dır. Eski kullanıcı sihirbazı görmez, bir kez "yeni görünüm" şeridi görür.
    // v6.3 göç ("ui63" yok): tema Karbon olur (kaldırılan daylight dahil), v5.1 varsayılanı sage ve eski photon Aurora olur.
    const bool pre51 = j["theme"].type != Json::Str;
    const bool pre63 = !(j["ui63"].type == Json::Bool && j["ui63"].b);
    c.accent = j["accent"].str("aurora");
    if (pre63 && (c.accent == "sage" || (pre51 && c.accent == "photon"))) c.accent = "aurora";
    if (c.accent != "aurora" && c.accent != "sage" && c.accent != "photon" && c.accent != "emerald" && c.accent != "ruby" &&
        c.accent != "violet")
        c.accent = "aurora";
    c.theme = !pre63 && j["theme"].str() == "obsidian" ? "obsidian" : "carbon";
    c.reduceMotion = j["reduceMotion"].type == Json::Bool && j["reduceMotion"].b;
    c.onboarded = pre51 || (j["onboarded"].type == Json::Bool && j["onboarded"].b);
    c.themeHintSeen = !pre63 && !(j["themeHintSeen"].type == Json::Bool && !j["themeHintSeen"].b);
    c.minimizeOnPlay = !(j["minimizeOnPlay"].type == Json::Bool && !j["minimizeOnPlay"].b);
    c.discordRpc = !(j["discordRpc"].type == Json::Bool && !j["discordRpc"].b);
    c.discordAppId = j["discordAppId"].str();
    c.graphicsBackend = j["graphicsBackend"].str("auto");
    if (c.graphicsBackend != "vulkan" && c.graphicsBackend != "opengl") c.graphicsBackend = "auto";
    c.gfxVulkanBad = j["gfxVulkanBad"].str();
    c.hudBackend = !(j["hudBackend"].type == Json::Bool && !j["hudBackend"].b);
    c.hudWatermark = !(j["hudWatermark"].type == Json::Bool && !j["hudWatermark"].b);
    c.gfxEngine = j["gfxEngine"].str("auto");
    if (c.gfxEngine != "hybridvk" && c.gfxEngine != "opengl") c.gfxEngine = "auto";
    auto flag = [&](const char* k, bool def) {
        const Json& v = j[k];
        return v.type == Json::Bool ? v.b : def;
    };
    c.gpuHigh = flag("gpuHigh", true), c.zgc = flag("zgc", false);
    c.perfAdaptive = flag("perfAdaptiveCap", false)  /* 7.1.2: eski "perfAdaptive" yok sayılır, varsayılan kapalı */, c.perfBattery = flag("perfBattery", true), c.perfVrr = flag("perfVrr", false);
    c.autoUpdate = !(j["autoUpdate"].type == Json::Bool && !j["autoUpdate"].b);  // v6.5: yalnızca açık false kapatır
    c.fairPlay = j["fairPlay"].type == Json::Bool && j["fairPlay"].b;  // yalnızca açık true açar
    {  // v7.3 Müzik Merkezi: bilinmeyen değerler varsayılana döner
        const Json& mv = j["musicVolume"];
        if (mv.type == Json::Num) c.musicVolume = std::max(0, std::min(100, static_cast<int>(mv.n)));
        c.musicStation = j["musicStation"].str();
        c.musicFolder = j["musicFolder"].str();
        auto pick = [&](const char* k, std::initializer_list<const char*> ok, std::string& dst) {
            const std::string v = j[k].str();
            for (const char* o : ok)
                if (v == o) dst = v;
        };
        pick("musicGameMusic", {"mute", "duck", "keep"}, c.musicGameMusic);
        pick("musicHud", {"off", "toast", "pinned"}, c.musicHud);
        pick("musicHudCorner", {"tl", "tr", "bl", "br"}, c.musicHudCorner);
        c.musicKeys = flag("musicKeys", true);
        const std::string sp = j["spotifyClientId"].str();  // v7.6 Spotify Connect: yalnızca 32 onaltılık karakter
        if (sp.size() == 32 && sp.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) c.spotifyClientId = sp;
    }
    for (const Json& g : j["gfxDisabled"].a)
        if (!g.str().empty() && g.str().find_first_of("/\\") == std::string::npos) c.gfxDisabled.push_back(g.str());
    for (const Json& h : j["approvedMods"].a) {
        std::string v = h.str();
        for (auto& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (v.size() == 64 && v.find_first_not_of("0123456789abcdef") == std::string::npos) c.approvedMods.push_back(v);
    }
    c.hudFps  = flag("hudFps", true);
    c.hudCps  = flag("hudCps", false);
    c.hudPing = flag("hudPing", false);
    c.hudZoom = flag("hudZoom", false);
    for (const Json& h : j["hudExtra"].a)
        if (hud_extra_valid(h.str()) && std::find(c.hudExtra.begin(), c.hudExtra.end(), h.str()) == c.hudExtra.end()) c.hudExtra.push_back(h.str());
    c.hudEditKey = j["hudEditKey"].str("RIGHT_SHIFT");
    if (!valid_zoom_key(c.hudEditKey) && c.hudEditKey != "RIGHT_SHIFT") c.hudEditKey = "RIGHT_SHIFT";
    c.zoomKey = j["zoomKey"].str("C");
    for (auto& ch : c.zoomKey) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (!valid_zoom_key(c.zoomKey)) c.zoomKey = "C";
    c.zoomFactor = static_cast<float>(j["zoomFactor"].num(4));
    if (!(c.zoomFactor >= 1.5f && c.zoomFactor <= 50.f)) c.zoomFactor = 4.f;
    c.lastGameStart = static_cast<long long>(j["lastGameStart"].num(0));
    c.lastGameDir   = j["lastGameDir"].str();
    c.lastCrashSeen = j["lastCrashSeen"].str();
    c.friendHub = j["friendHub"].str();
    if (c.friendHub.rfind("https://", 0) != 0) c.friendHub.clear();  // düz http ile cihaz anahtarı gönderilmez
    c.relayUrl = j["relayUrl"].str();
    if (c.relayUrl.rfind("https://", 0) != 0 && c.relayUrl.rfind("http://127.0.0.1:", 0) != 0) c.relayUrl.clear();
    c.capeId      = j["capeId"].str();
    c.mineskinKey = j["mineskinKey"].str();  // v6.2: yalnızca eski dosyadan taşımak için okunur, bir daha yazılmaz
    c.srBridge    = !(j["srBridge"].type == Json::Bool && !j["srBridge"].b);
    c.lookPublish = !(j["lookPublish"].type == Json::Bool && !j["lookPublish"].b);
    // v4.0: kategoriler. İlk açılışta yukarıdaki v3 ayarları varsayılan kategorilere kopyalanır.
    categories_read(j, c);
    category_migrate(c);
    category_apply(c, c.activeCategory, false);  // kayıtlı kategori değerleri geçerli
    return true;
}

bool config_save(const Config& cur) {
    Config c = cur;
    category_capture(c);  // sayfaların değiştirdiği çalışma alanları etkin kategoriye
    std::string s = "{\n";
    s += "  \"mcDir\": \"" + json_escape(c.mcDir) + "\",\n";
    s += "  \"versionId\": \"" + json_escape(c.versionId) + "\",\n";
    s += "  \"gameDir\": \"" + json_escape(c.homeGameDir) + "\",\n";
    s += "  \"java\": \"" + json_escape(c.java) + "\",\n";
    s += "  \"username\": \"" + json_escape(c.username) + "\",\n";
    s += "  \"skinModel\": \"" + json_escape(c.skinModel) + "\",\n";
    s += "  \"xmxMb\": " + std::to_string(c.xmxMb) + ",\n";
    s += "  \"gameWidth\": " + std::to_string(c.gameWidth) + ",\n";  // v1.2.3'ten beri okunuyor, yazılmıyordu
    s += "  \"gameHeight\": " + std::to_string(c.gameHeight) + ",\n";
    s += std::string("  \"benchmarkSkyOnly\": ") + (c.benchSkyOnly ? "true" : "false") + ",\n";
    s += "  \"selMc\": \"" + json_escape(c.selMc) + "\",\n";
    s += "  \"selLoader\": \"" + json_escape(c.selLoader) + "\",\n";
    s += std::string("  \"autoVersion\": ") + (c.autoVersion ? "true" : "false") + ",\n";
    s += "  \"msClientId\": \"" + json_escape(c.msClientId) + "\",\n";
    s += "  \"cfApiKey\": \"" + json_escape(c.cfApiKey) + "\",\n";
    s += "  \"language\": \"" + json_escape(c.language) + "\",\n";
    s += std::string("  \"askVirusTotal\": ") + (c.askVirusTotal ? "true" : "false") + ",\n";
    s += "  \"accent\": \"" + json_escape(c.accent) + "\",\n";
    s += std::string("  \"minimizeOnPlay\": ") + (c.minimizeOnPlay ? "true" : "false") + ",\n";
    s += std::string("  \"discordRpc\": ") + (c.discordRpc ? "true" : "false") + ",\n";
    s += "  \"discordAppId\": \"" + json_escape(c.discordAppId) + "\",\n";
    s += "  \"theme\": \"" + json_escape(c.theme) + "\",\n";
    s += "  \"ui63\": true,\n";  // v6.3 Pro Client göçü yapıldı
    s += std::string("  \"reduceMotion\": ") + (c.reduceMotion ? "true" : "false") + ",\n";
    s += std::string("  \"onboarded\": ") + (c.onboarded ? "true" : "false") + ",\n";
    s += std::string("  \"themeHintSeen\": ") + (c.themeHintSeen ? "true" : "false") + ",\n";
    s += "  \"graphicsBackend\": \"" + json_escape(c.graphicsBackend) + "\",\n";
    s += "  \"gfxVulkanBad\": \"" + json_escape(c.gfxVulkanBad) + "\",\n";
    s += std::string("  \"hudBackend\": ") + (c.hudBackend ? "true" : "false") + ",\n";
    s += std::string("  \"hudWatermark\": ") + (c.hudWatermark ? "true" : "false") + ",\n";
    s += "  \"gfxEngine\": \"" + json_escape(c.gfxEngine) + "\",\n";
    for (const auto& [k, v] : {std::pair<const char*, bool>{"gpuHigh", c.gpuHigh}, {"zgc", c.zgc}, {"perfAdaptiveCap", c.perfAdaptive},
                               {"perfBattery", c.perfBattery}, {"perfVrr", c.perfVrr}})
        s += std::string("  \"") + k + "\": " + (v ? "true" : "false") + ",\n";
    s += std::string("  \"autoUpdate\": ") + (c.autoUpdate ? "true" : "false") + ",\n";
    s += std::string("  \"fairPlay\": ") + (c.fairPlay ? "true" : "false") + ",\n";
    s += "  \"musicVolume\": " + std::to_string(c.musicVolume) + ",\n";
    s += "  \"musicStation\": \"" + json_escape(c.musicStation) + "\",\n";
    s += "  \"musicFolder\": \"" + json_escape(c.musicFolder) + "\",\n";
    s += "  \"musicGameMusic\": \"" + json_escape(c.musicGameMusic) + "\",\n";
    s += "  \"musicHud\": \"" + json_escape(c.musicHud) + "\",\n";
    s += "  \"musicHudCorner\": \"" + json_escape(c.musicHudCorner) + "\",\n";
    s += std::string("  \"musicKeys\": ") + (c.musicKeys ? "true" : "false") + ",\n";
    s += "  \"spotifyClientId\": \"" + json_escape(c.spotifyClientId) + "\",\n";
    s += "  \"gfxDisabled\": [";
    for (std::size_t i = 0; i < c.gfxDisabled.size(); ++i)
        s += std::string(i ? ", " : "") + "\"" + json_escape(c.gfxDisabled[i]) + "\"";
    s += "],\n";
    s += "  \"approvedMods\": [";
    for (std::size_t i = 0; i < c.approvedMods.size(); ++i)
        s += std::string(i ? ", " : "") + "\"" + json_escape(c.approvedMods[i]) + "\"";
    s += "],\n";
    auto b = [](bool v) { return v ? "true" : "false"; };
    s += std::string("  \"hudFps\": ") + b(c.hudFps) + ",\n";
    s += std::string("  \"hudCps\": ") + b(c.hudCps) + ",\n";
    s += std::string("  \"hudPing\": ") + b(c.hudPing) + ",\n";
    s += std::string("  \"hudZoom\": ") + b(c.hudZoom) + ",\n";
    s += "  \"hudExtra\": [";
    for (std::size_t i = 0; i < c.hudExtra.size(); ++i) s += std::string(i ? ", " : "") + "\"" + json_escape(c.hudExtra[i]) + "\"";
    s += "],\n";
    s += "  \"hudEditKey\": \"" + json_escape(c.hudEditKey) + "\",\n";
    s += "  \"zoomKey\": \"" + json_escape(c.zoomKey) + "\",\n";
    char zf[32];
    std::snprintf(zf, sizeof(zf), "%.2f", c.zoomFactor);
    s += std::string("  \"zoomFactor\": ") + zf + ",\n";
    s += "  \"lastGameStart\": " + std::to_string(c.lastGameStart) + ",\n";
    s += "  \"lastGameDir\": \"" + json_escape(c.lastGameDir) + "\",\n";
    s += "  \"lastCrashSeen\": \"" + json_escape(c.lastCrashSeen) + "\",\n";
    s += "  \"friendHub\": \"" + json_escape(c.friendHub) + "\",\n";
    if (!c.relayUrl.empty()) s += "  \"relayUrl\": \"" + json_escape(c.relayUrl) + "\",\n";
    s += "  \"capeId\": \"" + json_escape(c.capeId) + "\",\n";
    s += categories_json(c);
    s += std::string("  \"srBridge\": ") + (c.srBridge ? "true" : "false") + ",\n";
    s += std::string("  \"lookPublish\": ") + (c.lookPublish ? "true" : "false") + "\n}\n";
    return write_text(config_path(), s);
}

bool valid_zoom_key(const std::string& k) {
    if (k.size() == 1) return (k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9');
    if (k.size() >= 2 && k.size() <= 3 && k[0] == 'F') {
        const int n = std::atoi(k.c_str() + 1);
        return n >= 1 && n <= 12 && std::to_string(n) == k.substr(1);
    }
    static const char* named[] = {"LEFT_ALT", "RIGHT_ALT", "LEFT_CONTROL", "RIGHT_CONTROL", "LEFT_SHIFT", "RIGHT_SHIFT",
                                  "TAB", "CAPS_LOCK", "GRAVE_ACCENT", "MOUSE3", "MOUSE4", "MOUSE5"};
    for (const char* n : named)
        if (k == n) return true;
    return false;
}

const char* const kHudExtraIds[9] = {"coords", "dir", "clock", "day", "speed", "mem", "armor", "potions", "keys"};

bool hud_extra_valid(const std::string& id) {
    for (const char* k : kHudExtraIds)
        if (id == k) return true;
    return false;
}

std::string offline_uuid(const std::string& name) {
    unsigned char d[16];
    Md5().digest("OfflinePlayer:" + name, d);
    d[6] = (d[6] & 0x0f) | 0x30;  // sürüm 3
    d[8] = (d[8] & 0x3f) | 0x80;  // IETF varyantı
    static const char* hex = "0123456789abcdef";
    std::string r;
    for (unsigned char b : d) r += hex[b >> 4], r += hex[b & 15];
    return r;
}

LaunchTarget active_target(const Config& c) {
    if (c.selMc.empty()) return {c.versionId, c.gameDir, true};
    const std::string id = profile_id(c.selLoader, c.selMc);
    // v4.0: legacy olmayan kategori her sürümde kendi oyun klasörünü kullanır (modlar ve dünyalar ayrı kalır).
    return {id, c.catLegacy ? U(P(c.mcDir) / "versions" / id) : c.gameDir, false};
}

Auth offline_auth(const std::string& name) {
    Auth a;
    a.name = name;
    a.uuid = offline_uuid(name);
    a.token = a.uuid;  // çevrimdışı: herhangi bir metin
    return a;
}

bool build_command(const Config& c, const LaunchTarget& t, const Auth& auth, std::vector<std::string>& argv,
                   std::string& err, std::string& warn) {
    const fs::path mc  = P(c.mcDir);
    Json j;
    std::string jarId;
    if (!load_profile(mc, t.versionId, j, jarId, err)) return false;
    const fs::path ver = mc / "versions" / t.versionId;
    const std::string mainClass = j["mainClass"].str();
    if (mainClass.empty()) {
        err = "mainClass yok";
        return false;
    }

    // Classpath: kurallara uyan kütüphaneler (tekrarsız) + sürüm jar'ı.
    const char sep = is_windows() ? ';' : ':';
    std::string cp;
    std::set<std::string> seen, keys;
    int missing = 0;
    std::error_code ec;
    for (const Json& lib : j["libraries"].a) {  // önce yükleyici profili, sonra vanilla (load_profile sırası)
        if (!rules_allow(lib["rules"])) continue;
        const std::string name = lib["name"].str();
        if (!keys.insert(lib_key(name)).second) continue;  // v7.2: yükleyicinin LWJGL'i vanilla'nınkinin yerine
        if (native_lib_skipped(name, host_os(), host_arch())) continue;
        // v7.2: yalnız yerel arşivi olan eski kütüphane (lwjgl-platform...) sınıf yoluna girmez; natives/ klasörüne açılır.
        if (lib.has("natives") && lib["downloads"]["artifact"].type != Json::Obj && !lib.has("artifact")) continue;
        std::string rel = lib["artifact"]["path"].str(lib["downloads"]["artifact"]["path"].str());
        if (rel.empty()) rel = maven_path(name);
        if (rel.empty() || !seen.insert(rel).second) continue;
        const fs::path p = mc / "libraries" / P(rel);
        if (!fs::exists(p, ec)) {
            ++missing;
            if (missing <= 3) warn += "Eksik kutuphane: " + rel + "\n";
            continue;
        }
        cp += U(p);
        cp += sep;
    }
    if (missing > 3) warn += "... toplam " + std::to_string(missing) + " eksik kutuphane\n";
    const fs::path jar = mc / "versions" / jarId / (jarId + ".jar");
    if (!fs::exists(jar, ec)) {
        err = "Oyun jar'i yok: " + U(jar);
        return false;
    }
    cp += U(jar);

    // v7.2: 1.7.2 öncesi sürümler sesleri sanal asset klasöründen okur (--assetsDir ${game_assets}).
    const std::string assetId = j["assetIndex"]["id"].str(j["assets"].str());
    fs::path gameAssets = mc / "assets";
    {
        std::string itext;
        Json idx;
        if (!assetId.empty() && safe_name(assetId) && read_text(mc / "assets" / "indexes" / (assetId + ".json"), itext) &&
            json_parse(itext, idx) && assets_virtual(idx))
            gameAssets = mc / "assets" / "virtual" / P(assetId);
    }
    const std::map<std::string, std::string> vars = {
        {"auth_player_name", auth.name},
        {"version_name", t.versionId},
        {"game_directory", t.gameDir},
        {"assets_root", U(mc / "assets")},
        {"game_assets", U(gameAssets)},
        {"assets_index_name", assetId},
        {"auth_uuid", auth.uuid},
        {"auth_access_token", auth.token},
        {"auth_session", auth.token},
        {"clientid", auth.clientId},
        {"auth_xuid", auth.xuid},
        {"user_type", auth.userType},
        {"user_properties", "{}"},
        {"version_type", j["type"].str("release")},
        {"natives_directory", U(ver / "natives")},
        {"launcher_name", "PhotonPulseLauncher"},
        {"launcher_version", kLauncherVersion + 1},  // "v" olmadan
        {"classpath", cp},
        {"classpath_separator", std::string(1, sep)},
        {"library_directory", U(mc / "libraries")},
    };

    argv.clear();
    // v7.2: HybridEngine (Lite dahil) Java 21 ister; Mojang'ın eski sürümler için istediği 8/16/17 yerine 21 kullanılır.
    std::string javaComp = j["javaVersion"]["component"].str("java-runtime-delta");
    if (!t.home) javaComp = engine_java_component(c.selMc, c.selLoader, javaComp);  // her kategoride (legacy dahil)
    const bool java21 = javaComp == "java-runtime-delta" || j["javaVersion"]["majorVersion"].num(21) >= 21;
    argv.push_back(find_java(c, t, javaComp));
    argv.push_back("-Xmx" + std::to_string(c.xmxMb) + "M");
    argv.push_back("-Xms512M");
    argv.push_back("-Dhybridengine.launcher=1");  // mod, kendi launcher'ımızdan açıldığını bilir
    // Oyun içi hesap ekranı (yalnızca HybridEngine profili, ana menü): şifreli hesap dosyasının yolu.
    if (t.home) argv.push_back("-Dppl.accounts=" + U(mc / "photonpulse" / "accounts.bin"));
    if (j["arguments"].has("jvm")) {
        // v6.2: sürüm/yükleyici JSON'u ajan, yerel kütüphane ya da çökme komutu enjekte edemez (-javaagent, -agentpath...).
        std::vector<std::string> jvm;
        add_args(j["arguments"]["jvm"], vars, jvm);
        for (auto& a : jvm) {
            if (jvm_arg_allowed(a)) argv.push_back(std::move(a));
            else warn += "Guvensiz JVM argumani atlandi: " + a.substr(0, 60) + "\n";
        }
    } else {
        // Eski biçimde kural yok; GLFW (LWJGL 3) macOS'ta ana thread ister. LWJGL 2 (1.12.2 ve öncesi) bu bayrakla donar.
        if (is_macos() && !uses_lwjgl2(j)) argv.push_back("-XstartOnFirstThread");
        argv.push_back("-Djava.library.path=" + vars.at("natives_directory"));
        argv.push_back("-cp");
        argv.push_back(cp);
    }
    // G1 ayarları sürüm JSON'unun JVM argümanlarından sonra: aynı bayrak tekrar gelirse sonuncusu geçerli.
    // G1NewSizePercent deneysel bayraktır, UnlockExperimentalVMOptions ondan önce gelmeli.
    // v7.1: isteğe bağlı Generational ZGC (Java 21+; duraklamalar ~1 ms, biraz daha fazla RAM/CPU kullanır).
    if (c.zgc && java21) {
        for (const char* f : {"-XX:+UseZGC", "-XX:+ZGenerational", "-XX:+AlwaysPreTouch"}) argv.push_back(f);
    } else {
        for (const char* f : {"-XX:+UseG1GC", "-XX:MaxGCPauseMillis=10", "-XX:+UnlockExperimentalVMOptions",
                              "-XX:G1NewSizePercent=20", "-XX:+AlwaysPreTouch"})
            argv.push_back(f);
    }
    for (auto& a : perf_jvm_args(c)) argv.push_back(std::move(a));
    // Ultra Benchmark (benchmark.skyOnly=true) ile açılışta LWJGL'nin çağrı başı kontrolleri kapatılır. Normal oyunda
    // eklenmez: kontrolsüz hatalı bir GL çağrısı okunur bir istisna yerine JVM çökmesi verir.
    Props rp;
    if (t.home && rp.load(P(c.gameDir) / "hybridengine" / "render.properties") && rp.get("benchmark.skyOnly", "false") == "true")
        argv.push_back("-Dorg.lwjgl.util.NoChecks=true");
    argv.push_back(mainClass);
    if (j["arguments"].has("game")) {
        add_args(j["arguments"]["game"], vars, argv);
    } else {  // eski biçim: tek satır minecraftArguments
        const std::string legacy = substitute(j["minecraftArguments"].str(), vars);
        std::size_t s = 0;
        for (std::size_t i = 0; i <= legacy.size(); ++i)
            if (i == legacy.size() || legacy[i] == ' ') {
                if (i > s) argv.push_back(legacy.substr(s, i - s));
                s = i + 1;
            }
    }
    // Sürüm JSON'undaki has_custom_resolution kuralı hiç eşleşmez (rules_allow), bu yüzden tekrar oluşmaz.
    argv.push_back("--width");
    argv.push_back(std::to_string(c.gameWidth));
    argv.push_back("--height");
    argv.push_back(std::to_string(c.gameHeight));
    return true;
}

} // namespace hl

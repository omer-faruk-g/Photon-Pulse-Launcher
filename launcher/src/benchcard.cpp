// benchcard.cpp — benchmark kartı: JSON okuma + yazılımsal vektör çizici (bkz. benchcard.h).
#include "benchcard.h"

#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "i18n.h"
#include "launch.h"  // kLauncherVersion
#include "json.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace hl {

namespace {

struct Rgb {
    float r, g, b;
};
Rgb hex(unsigned v) { return {((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f}; }
Rgb mixc(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

Rgb accent_rgb(const std::string& k) {  // ui_palette.cpp kAccents ile aynı
    if (k == "photon") return hex(0x4C8DEF);
    if (k == "emerald") return hex(0x10B981);
    if (k == "ruby") return hex(0xE0314F);
    if (k == "violet") return hex(0x8B5CF6);
    return hex(0x8BA888);  // v5.1 adaçayı (varsayılan)
}

// ---- Tuval: doğrusal RGB, kaynak-üstü karıştırma ----
struct Canvas {
    int w, h;
    std::vector<float> px;  // r g b
    Canvas(int W, int H, Rgb bg) : w(W), h(H), px(static_cast<std::size_t>(W) * H * 3) {
        for (std::size_t i = 0; i < px.size(); i += 3) px[i] = bg.r, px[i + 1] = bg.g, px[i + 2] = bg.b;
    }
    void blend(int x, int y, Rgb c, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        a = std::min(a, 1.f);
        float* p = &px[(static_cast<std::size_t>(y) * w + x) * 3];
        p[0] += (c.r - p[0]) * a, p[1] += (c.g - p[1]) * a, p[2] += (c.b - p[2]) * a;
    }
    // Yuvarlatılmış dikdörtgen (işaretli uzaklık alanı, 1 px yumuşak kenar). top/bottom: dikey degrade.
    void rrect(float x0, float y0, float x1, float y1, float r, Rgb top, Rgb bottom, float a) {
        for (int y = std::max(0, int(y0) - 1); y <= std::min(h - 1, int(y1) + 1); ++y)
            for (int x = std::max(0, int(x0) - 1); x <= std::min(w - 1, int(x1) + 1); ++x) {
                const float cx = std::clamp(x + 0.5f, x0 + r, x1 - r), cy = std::clamp(y + 0.5f, y0 + r, y1 - r);
                const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy) - r;
                const float cov = std::clamp(0.5f - d, 0.f, 1.f);
                if (cov > 0) blend(x, y, mixc(top, bottom, std::clamp((y - y0) / std::max(1.f, y1 - y0), 0.f, 1.f)), cov * a);
            }
    }
    void rrect_stroke(float x0, float y0, float x1, float y1, float r, Rgb c, float a, float t = 1.f) {
        for (int y = std::max(0, int(y0) - 2); y <= std::min(h - 1, int(y1) + 2); ++y)
            for (int x = std::max(0, int(x0) - 2); x <= std::min(w - 1, int(x1) + 2); ++x) {
                const float cx = std::clamp(x + 0.5f, x0 + r, x1 - r), cy = std::clamp(y + 0.5f, y0 + r, y1 - r);
                const float d = std::fabs(std::hypot(x + 0.5f - cx, y + 0.5f - cy) - r) - t * 0.5f;
                blend(x, y, c, std::clamp(0.5f - d, 0.f, 1.f) * a);
            }
    }
    void glow(float cx, float cy, float rad, Rgb c, float a) {
        for (int y = std::max(0, int(cy - rad)); y < std::min(h, int(cy + rad)); ++y)
            for (int x = std::max(0, int(cx - rad)); x < std::min(w, int(cx + rad)); ++x) {
                const float d = std::hypot(x - cx, y - cy) / rad;
                if (d < 1) blend(x, y, c, a * (1 - d) * (1 - d));
            }
    }
    void line(float ax, float ay, float bx, float by, float t, Rgb c, float a) {  // kapsül
        const float minx = std::min(ax, bx) - t, maxx = std::max(ax, bx) + t, miny = std::min(ay, by) - t, maxy = std::max(ay, by) + t;
        const float dx = bx - ax, dy = by - ay, ll = std::max(1e-4f, dx * dx + dy * dy);
        for (int y = std::max(0, int(miny)); y <= std::min(h - 1, int(maxy)); ++y)
            for (int x = std::max(0, int(minx)); x <= std::min(w - 1, int(maxx)); ++x) {
                const float px_ = x + 0.5f - ax, py_ = y + 0.5f - ay;
                const float k = std::clamp((px_ * dx + py_ * dy) / ll, 0.f, 1.f);
                const float d = std::hypot(px_ - dx * k, py_ - dy * k) - t * 0.5f;
                blend(x, y, c, std::clamp(0.5f - d, 0.f, 1.f) * a);
            }
    }
    void ring(float cx, float cy, float r, float t, Rgb c, float a, bool fill = false) {
        for (int y = std::max(0, int(cy - r - t)); y <= std::min(h - 1, int(cy + r + t)); ++y)
            for (int x = std::max(0, int(cx - r - t)); x <= std::min(w - 1, int(cx + r + t)); ++x) {
                const float dist = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                const float d = fill ? dist - r : std::fabs(dist - r) - t * 0.5f;
                blend(x, y, c, std::clamp(0.5f - d, 0.f, 1.f) * a);
            }
    }
    bool png(const fs::path& out) const {
        std::vector<unsigned char> b(static_cast<std::size_t>(w) * h * 3);
        for (std::size_t i = 0; i < b.size(); ++i) b[i] = static_cast<unsigned char>(std::lround(std::clamp(px[i], 0.f, 1.f) * 255));
        int len = 0;
        unsigned char* mem = stbi_write_png_to_mem(b.data(), w * 3, w, h, 3, &len);
        if (!mem) return false;
        const bool ok = write_text(out, std::string(reinterpret_cast<char*>(mem), static_cast<std::size_t>(len)));
        STBIW_FREE(mem);
        return ok;
    }
};

// ---- Metin (stb_truetype) ----
struct Font {
    std::string data;
    stbtt_fontinfo info{};
    bool ok = false;
    bool load(const std::vector<const char*>& paths) {
        for (const char* p : paths)
            if (read_text(P(p), data) && stbtt_InitFont(&info, reinterpret_cast<const unsigned char*>(data.data()), 0)) return ok = true;
        return false;
    }
};

std::u32string utf8(const std::string& s) {
    std::u32string out;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        char32_t cp = n == 1 ? c : n == 2 ? c & 31 : n == 3 ? c & 15 : c & 7;
        for (int k = 1; k < n && i + k < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 63);
        out += cp, i += static_cast<std::size_t>(n);
    }
    return out;
}

float text_w(const Font& f, float px, const std::string& s) {
    const float sc = stbtt_ScaleForPixelHeight(&f.info, px);
    float w = 0;
    const std::u32string u = utf8(s);
    for (std::size_t i = 0; i < u.size(); ++i) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f.info, static_cast<int>(u[i]), &adv, &lsb);
        w += adv * sc;
        if (i + 1 < u.size()) w += sc * stbtt_GetCodepointKernAdvance(&f.info, static_cast<int>(u[i]), static_cast<int>(u[i + 1]));
    }
    return w;
}

// y: taban çizgisi. maxW > 0 ise sığmayan metin "..." ile kısaltılır.
void text(Canvas& cv, const Font& f, float px, float x, float y, Rgb c, const std::string& s0, float a = 1.f, float maxW = 0) {
    std::string s = s0;
    if (maxW > 0 && text_w(f, px, s) > maxW) {
        while (!s.empty() && text_w(f, px, s + "...") > maxW) {
            s.pop_back();
            while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
        }
        s += "...";
    }
    const float sc = stbtt_ScaleForPixelHeight(&f.info, px);
    const std::u32string u = utf8(s);
    for (std::size_t i = 0; i < u.size(); ++i) {
        const int cp = static_cast<int>(u[i]);
        int adv, lsb, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&f.info, cp, &adv, &lsb);
        const float sx = x - std::floor(x);
        stbtt_GetCodepointBitmapBoxSubpixel(&f.info, cp, sc, sc, sx, 0, &x0, &y0, &x1, &y1);
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            std::vector<unsigned char> bmp(static_cast<std::size_t>(gw) * gh);
            stbtt_MakeCodepointBitmapSubpixel(&f.info, bmp.data(), gw, gh, gw, sc, sc, sx, 0, cp);
            for (int yy = 0; yy < gh; ++yy)
                for (int xx = 0; xx < gw; ++xx)
                    cv.blend(int(std::floor(x)) + x0 + xx, int(std::lround(y)) + y0 + yy, c, a * bmp[static_cast<std::size_t>(yy) * gw + xx] / 255.f);
        }
        x += adv * sc;
        if (i + 1 < u.size()) x += sc * stbtt_GetCodepointKernAdvance(&f.info, cp, static_cast<int>(u[i + 1]));
    }
}

std::string fmt(double v, int dec) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.*f", dec, v);
    return b;
}

// v5.1 Sakin Gece renkleri (kart her temada koyudur: paylaşılan görsel).
const Rgb kBgC = hex(0x181A20), kCardC = hex(0x22252D), kTextC = hex(0xF4F1EA), kMutedC = hex(0x9A9EAA), kLine = hex(0x30333D);

// v7.1: kartın "Grafik motoru" satırı: hat etiketi (varsa) + OpenGL'e göre kazanç.
std::string engine_line(const BenchResult& r) {
    std::string s = !r.pipeline.empty() ? r.pipeline
                    : r.renderer.empty() ? std::string("-")
                                         : r.renderer + (r.backendDetail.empty() ? "" : " (" + r.backendDetail + ")");
    if (r.hasGain) {
        char b[64];
        std::snprintf(b, sizeof(b), "  %+.0f%% ", r.gainPct);
        s += b, s += T("OpenGL'e göre");
    }
    return s;
}

} // namespace

bool bench_is_opengl(const std::string& p) { return p.empty() || p.rfind("OpenGL", 0) == 0; }

bool bench_compare(const fs::path& gameDir, const fs::path& benchJson, BenchResult& r) {
    r.hasGain = false;
    if (bench_is_opengl(r.pipeline) || r.avgFps <= 0) return false;
    const std::string me = U(benchJson.filename());
    const auto files = bench_new_files(gameDir, "");
    for (auto it = files.rbegin(); it != files.rend(); ++it) {
        if (U(it->filename()) >= me) continue;
        std::string text, err;
        BenchResult o;
        if (!read_text(*it, text) || !bench_parse(text, o, err)) continue;
        if (o.pipeline.empty() || !bench_is_opengl(o.pipeline) || o.avgFps <= 0) continue;  // v7.0 öncesi dosyalar hat yazmaz
        if (!r.mc.empty() && o.mc != r.mc) continue;
        r.gainPct = (r.avgFps / o.avgFps - 1.0) * 100.0, r.hasGain = true;
        return true;
    }
    return false;
}

bool bench_parse(const std::string& json, BenchResult& r, std::string& err) {
    Json j;
    if (!json_parse(json, j, &err)) return false;
    if (j.type != Json::Obj) return err = "nesne değil", false;
    r = BenchResult{};
    r.time = j["time"].str(), r.mc = j["mc"].str(), r.gpu = j["gpu"].str(), r.cpu = j["cpu"].str();
    r.renderer = j["backend"].str(j["renderer"].str()), r.backendDetail = j["backendDetail"].str();
    r.category = j["category"].str(), r.player = j["player"].str(), r.loader = j["loader"].str();
    auto num = [&](const char* k) {
        const double v = j[k].num(0);
        return std::isfinite(v) && v >= 0 && v < 1e7 ? v : 0.0;
    };
    r.avgFps = num("avgFps"), r.peakFps = num("peakFps"), r.low1Fps = num("low1Fps");
    r.frameMs = num("frameMs"), r.seconds = num("seconds"), r.samples = static_cast<long long>(num("samples"));
    if (r.frameMs <= 0 && r.avgFps > 0) r.frameMs = 1000.0 / r.avgFps;
    r.pipeline = j["pipeline"].str();
    if (j["culledPct"].type == Json::Num) {
        const double c = j["culledPct"].num(-1);
        r.culledPct = std::isfinite(c) && c >= 0 && c <= 100 ? c : -1;
    }
    for (const Json& m : j["mods"].a) {
        ModCost c{m["id"].str(), m["name"].str(), m["ms"].num(0), m["share"].num(0)};
        if (c.id.empty() || !std::isfinite(c.ms) || c.ms < 0) continue;
        if (c.name.empty()) c.name = c.id;
        r.mods.push_back(c);
    }
    std::stable_sort(r.mods.begin(), r.mods.end(), [](const ModCost& a, const ModCost& b) { return a.ms > b.ms; });
    // v5.1 kare süresi serisi: [ortalama, en kötü] çiftleri. Bozuk nokta atlanır, en çok 1800 (son 30 dakika).
    for (const Json& p : j["frametimes"].a) {
        if (p.a.size() < 2) continue;
        const double av = p.a[0].num(-1), wo = p.a[1].num(-1);
        if (!std::isfinite(av) || !std::isfinite(wo) || av <= 0 || av > 5000 || wo < 0 || wo > 5000) continue;
        r.frametimes.push_back(FramePoint{static_cast<float>(av), static_cast<float>(std::max(av, wo))});
    }
    if (r.frametimes.size() > 1800) r.frametimes.erase(r.frametimes.begin(), r.frametimes.end() - 1800);
    return true;
}

bool bench_card_png(const BenchResult& r, const std::string& accentKey, const fs::path& out, std::string& err) {
    Font reg, bold;
    reg.load({"C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
              "/usr/share/fonts/dejavu/DejaVuSans.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf"});
    bold.load({"C:/Windows/Fonts/seguisb.ttf", "C:/Windows/Fonts/segoeuib.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
               "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
               "/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/Library/Fonts/Arial Bold.ttf"});
    if (!reg.ok) return err = "yazı tipi bulunamadı (Segoe UI / DejaVu Sans)", false;
    if (!bold.ok) bold = reg;
    const Rgb acc = accent_rgb(accentKey), accHi = mixc(acc, hex(0xFFFFFF), 0.25f);
    const int W = 1200, H = 630;
    Canvas cv(W, H, kBgC);
    cv.glow(W - 120.f, -40.f, 620.f, acc, 0.22f);
    cv.glow(80.f, H + 60.f, 520.f, acc, 0.10f);

    // Üst şerit: logo (vurgu halkası + nabız çizgisi) + başlık
    cv.ring(76, 74, 26, 0, acc, 0.16f, true);
    cv.ring(76, 74, 26, 2.6f, acc, 1.f);
    const float k = 26 / 10.f;
    const float pts[][2] = {{-7, 0}, {-3, 0}, {-1, -5}, {1.5f, 5}, {3.5f, 0}, {7, 0}};
    for (int i = 0; i < 5; ++i) cv.line(76 + pts[i][0] * k, 74 + pts[i][1] * k, 76 + pts[i + 1][0] * k, 74 + pts[i + 1][1] * k, 2.8f, accHi, 1.f);
    text(cv, bold, 30, 120, 72, kTextC, "Photon Pulse");
    text(cv, reg, 19, 120, 100, kMutedC, T("HybridEngine benchmark kartı"));
    const std::string when = r.time.empty() ? "" : r.time;
    text(cv, reg, 19, W - 56 - text_w(reg, 19, when), 72, kMutedC, when);
    if (!r.category.empty()) {
        const float tw = text_w(bold, 17, r.category);
        cv.rrect(W - 56 - tw - 32, 84, W - 56.f, 114, 15, acc, acc, 0.22f);
        text(cv, bold, 17, W - 56 - tw - 16, 105, accHi, r.category);
    }

    // Sol: büyük ortalama FPS + üç küçük kutucuk
    cv.rrect(48, 140, 700, 582, 22, kCardC, mixc(kCardC, kBgC, 0.4f), 0.92f);
    cv.rrect_stroke(48, 140, 700, 582, 22, kLine, 1.f);
    text(cv, reg, 20, 80, 190, kMutedC, T("Ortalama FPS"));
    const std::string avg = fmt(r.avgFps, r.avgFps < 100 ? 1 : 0);
    text(cv, bold, 128, 74, 318, kTextC, avg);
    cv.rrect(82, 336, 82 + std::min(560.f, text_w(bold, 128, avg) - 8), 340, 2, acc, accHi, 1.f);
    struct Tile {
        const char* label;
        std::string value;
    } tiles[] = {{T("Zirve FPS"), fmt(r.peakFps, 0)}, {T("%1 düşük FPS"), r.low1Fps > 0 ? fmt(r.low1Fps, 0) : "-"},
                 {T("Kare süresi"), fmt(r.frameMs, 2) + " ms"}};
    for (int i = 0; i < 3; ++i) {
        const float x0 = 80 + i * 202.f;
        cv.rrect(x0, 370, x0 + 186, 456, 16, hex(0x1D2028), hex(0x1A1D24), 1.f);
        text(cv, reg, 16, x0 + 18, 400, kMutedC, tiles[i].label, 1.f, 150);
        text(cv, bold, 30, x0 + 18, 440, kTextC, tiles[i].value, 1.f, 150);
    }
    struct Info {
        const char* label;
        std::string value;
    } info[] = {{"GPU", r.gpu.empty() ? "-" : r.gpu}, {"CPU", r.cpu.empty() ? "-" : r.cpu},
                {"Minecraft", r.mc.empty() ? std::string("-") : r.mc},
                {T("Grafik motoru"), engine_line(r)}};
    for (int i = 0; i < 4; ++i) {  // v5.0: dört satır (grafik motoru ayrı satırda)
        text(cv, bold, 16, 80, 486 + i * 26.f, kMutedC, info[i].label);
        text(cv, reg, 17, 200, 486 + i * 26.f, kTextC, info[i].value, 1.f, 480);
    }

    // Sağ: en çok süre alan modlar (yatay çubuklar)
    cv.rrect(724, 140, W - 48.f, 582, 22, kCardC, mixc(kCardC, kBgC, 0.4f), 0.92f);
    cv.rrect_stroke(724, 140, W - 48.f, 582, 22, kLine, 1.f);
    text(cv, bold, 20, 756, 190, kTextC, T("En çok FPS yiyen modlar"));
    if (r.mods.empty()) {
        text(cv, reg, 17, 756, 236, kMutedC, T("Mod FPS Analizi kapalıydı."), 1.f, 380);
    } else {
        const double top = std::max(0.01, r.mods.front().ms);
        const std::size_t n = std::min<std::size_t>(5, r.mods.size());
        for (std::size_t i = 0; i < n; ++i) {
            const float y = 232 + i * 64.f;
            text(cv, reg, 18, 756, y, kTextC, r.mods[i].name, 1.f, 270);
            const std::string ms = fmt(r.mods[i].ms, 2) + " ms";
            text(cv, bold, 18, W - 80 - text_w(bold, 18, ms), y, i == 0 ? accHi : kTextC, ms);
            const float bw = (W - 80 - 756) * static_cast<float>(std::clamp(r.mods[i].ms / top, 0.03, 1.0));
            cv.rrect(756, y + 14, W - 80.f, y + 22, 4, hex(0x23262E), hex(0x23262E), 1.f);
            cv.rrect(756, y + 14, 756 + bw, y + 22, 4, acc, accHi, i == 0 ? 1.f : 0.65f);
        }
        if (r.samples > 0) text(cv, reg, 14, 756, 560, kMutedC, std::to_string(r.samples) + " " + T("örnek, tahmini değerler"));
    }
    text(cv, reg, 15, 48, 612, kMutedC, (std::string("Photon Pulse Launcher ") + kLauncherVersion + "  ·  HybridEngine").c_str());
    if (!cv.png(out)) return err = "PNG yazılamadı: " + U(out), false;
    return true;
}

std::string cpu_name() {
#ifdef _WIN32
    char buf[256] = {0};
    DWORD n = sizeof(buf);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
                     RRF_RT_REG_SZ, nullptr, buf, &n) == ERROR_SUCCESS) {
        std::string s = buf;
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s.substr(s.find_first_not_of(' ') == std::string::npos ? 0 : s.find_first_not_of(' '));
    }
    return "";
#elif defined(__APPLE__)
    char buf[256] = {0};
    std::size_t n = sizeof(buf) - 1;
    if (sysctlbyname("machdep.cpu.brand_string", buf, &n, nullptr, 0) != 0) return "";  // "Apple M3 Pro" / "Intel(R) Core..."
    return std::string(buf);
#else
    std::string t;
    if (!read_text("/proc/cpuinfo", t)) return "";
    for (const char* key : {"model name", "Hardware", "Processor"}) {
        const std::size_t p = t.find(std::string("\n") + key);
        const std::size_t at = t.rfind(key, 0) == 0 ? 0 : p == std::string::npos ? p : p + 1;
        if (at == std::string::npos) continue;
        const std::size_t c = t.find(':', at), e = t.find('\n', at);
        if (c == std::string::npos || c > e) continue;
        std::string v = t.substr(c + 1, e - c - 1);
        v.erase(0, v.find_first_not_of(" \t"));
        if (!v.empty()) return v;
    }
    return "";
#endif
}

std::vector<fs::path> bench_new_files(const fs::path& gameDir, const std::string& after) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(gameDir / "hybridengine" / "bench", ec)) {
        const fs::path& p = e.path();
        if (!e.is_regular_file(ec) || p.extension() != ".json") continue;
        if (U(p.filename()) > after) out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return a.filename() < b.filename(); });
    return out;
}

fs::path bench_card_path(const fs::path& gameDir, const fs::path& benchJson) {
    return gameDir / "screenshots" / ("ppl-bench-" + U(benchJson.stem()) + ".png");
}

} // namespace hl

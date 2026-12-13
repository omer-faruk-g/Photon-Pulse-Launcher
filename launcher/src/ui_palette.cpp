// ui_palette.cpp — v5.1 renk belirteçleri (ui_palette.h): iki tema, vurgular, kontrast hesabı ve tema geçişi karışımı.
#include "ui_palette.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace hl::ui {

const ThemeDef kThemes[kThemeCount] = {
    {"carbon", "Karbon"},
    {"obsidian", "Sakin Gece"},
};

#define PPL_RGB(r, g, b) ImVec4((r) / 255.f, (g) / 255.f, (b) / 255.f, 1)
const AccentDef kAccents[kAccentCount] = {
    {"aurora", "Aurora", PPL_RGB(16, 185, 129), PPL_RGB(6, 182, 212)},          // #10B981 -> #06B6D4
    {"sage", "Adaçayı", PPL_RGB(139, 168, 136), PPL_RGB(139, 168, 136)},        // #8BA888
    {"photon", "Photon Mavi", PPL_RGB(76, 141, 239), PPL_RGB(76, 141, 239)},     // #4C8DEF
    {"emerald", "Zümrüt", PPL_RGB(16, 185, 129), PPL_RGB(16, 185, 129)},         // #10B981
    {"ruby", "Yakut", PPL_RGB(224, 49, 79), PPL_RGB(224, 49, 79)},               // #E0314F
    {"violet", "Mor", PPL_RGB(139, 92, 246), PPL_RGB(139, 92, 246)},             // #8B5CF6
};
#undef PPL_RGB

int theme_index(const std::string& key) {
    for (int i = 0; i < kThemeCount; ++i)
        if (key == kThemes[i].key) return i;
    return 0;
}

int accent_index(const char* key) {
    for (int i = 0; i < kAccentCount; ++i)
        if (key && std::strcmp(key, kAccents[i].key) == 0) return i;
    return 0;
}

ImVec4 hex_color(unsigned rgb, float a) {
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFF) / 255.f, static_cast<float>((rgb >> 8) & 0xFF) / 255.f,
                  static_cast<float>(rgb & 0xFF) / 255.f, a);
}

ImVec4 mix(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

ImVec4 over(const ImVec4& fg, const ImVec4& bg) {
    const float a = std::clamp(fg.w, 0.f, 1.f);
    return ImVec4(fg.x * a + bg.x * (1 - a), fg.y * a + bg.y * (1 - a), fg.z * a + bg.z * (1 - a), 1.f);
}

float luminance(const ImVec4& c) {
    auto lin = [](float v) {
        v = std::clamp(v, 0.f, 1.f);
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * lin(c.x) + 0.7152f * lin(c.y) + 0.0722f * lin(c.z);
}

float contrast(const ImVec4& a, const ImVec4& b) {
    const float la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

ImVec4 ensure_contrast(const ImVec4& c, const ImVec4& bg, float ratio) {
    const ImVec4 target = luminance(bg) > 0.4f ? ImVec4(0, 0, 0, c.w) : ImVec4(1, 1, 1, c.w);
    ImVec4 out = c;
    for (int i = 1; i <= 40 && contrast(out, bg) < ratio; ++i) out = mix(c, target, static_cast<float>(i) / 40.f);
    return out;
}

namespace {

// Vurgu dolgusu üstündeki yazı: üç adaydan en okunaklısı (beyaz, gece zemini, gündüz metni).
ImVec4 best_on(const ImVec4& fill) {
    const ImVec4 cands[] = {ImVec4(1, 1, 1, 1), hex_color(0x181A20), hex_color(0x2D3142)};
    ImVec4 best = cands[0];
    for (const ImVec4& c : cands)
        if (contrast(c, fill) > contrast(best, fill)) best = c;
    return best;
}

Palette obsidian() {
    Palette p;
    p.light = false;
    p.bg = hex_color(0x181A20);
    p.side = hex_color(0x1C1E25, 0.78f);
    p.card = hex_color(0x23262E, 0.62f);
    p.border = hex_color(0xF4F1EA, 0.09f);
    p.frame = hex_color(0x2B2E37, 0.92f);
    p.popup = hex_color(0x1F2128, 0.98f);
    p.text = hex_color(0xF4F1EA);
    p.muted = hex_color(0x9A9EAA);
    p.logText = hex_color(0xC9C6BF);
    p.second = hex_color(0xE07A5F);
    p.secondInk = p.second;  // #E07A5F / #181A20 = 5,9:1
    p.ok = hex_color(0x8FCF9F);
    p.warn = hex_color(0xF0A97A);
    p.hover = ImVec4(1, 1, 1, 0.045f);
    p.highlight = ImVec4(1, 1, 1, 0.07f);
    p.shadow = ImVec4(0, 0, 0, 0.22f);
    return p;
}

// v6.3 Pro Client: karbon siyahı zemin, derin grafit cam paneller, 1 px ince ışık kenarı, net beyaz yazı.
Palette carbon() {
    Palette p;
    p.light = false;
    p.bg = hex_color(0x0F1115);
    p.side = hex_color(0x12151B, 0.94f);
    p.card = hex_color(0x171A21, 0.88f);
    p.border = hex_color(0xFFFFFF, 0.08f);
    p.frame = hex_color(0x1F232C, 0.96f);
    p.popup = hex_color(0x14171D, 0.99f);
    p.text = hex_color(0xF5F7FA);
    p.muted = hex_color(0xA3ABB8);
    p.logText = hex_color(0xC8CDD6);
    p.second = hex_color(0x06B6D4);
    p.secondInk = hex_color(0x22D3EE);  // camgöbeği metin tonu (#0F1115 üstünde 10:1)
    p.ok = hex_color(0x34D399);
    p.warn = hex_color(0xFBBF24);
    p.hover = ImVec4(1, 1, 1, 0.05f);
    p.highlight = ImVec4(1, 1, 1, 0.08f);
    p.shadow = ImVec4(0, 0, 0, 0.38f);
    p.blob = 0.55f;
    return p;
}

} // namespace

Palette make_palette(int theme, int accent) {
    Palette p = theme == 1 ? obsidian() : carbon();
    const AccentDef& ad = kAccents[accent < 0 || accent >= kAccentCount ? 0 : accent];
    const ImVec4 a = ad.color;
    p.accent = a;
    p.accent2 = ad.color2;
    p.accentInk = ensure_contrast(a, p.bg, 4.6f);
    p.accentHi = mix(a, ImVec4(1, 1, 1, 1), 0.16f);
    p.accentLo = mix(a, ImVec4(0, 0, 0, 1), 0.18f);
    // Degradenin iki ucunda da okunur yazı: iki dolgunun daha zayıf kontrastına göre seçilir.
    p.onAccent = best_on(contrast(ImVec4(1, 1, 1, 1), a) < contrast(ImVec4(1, 1, 1, 1), ad.color2) ? a : ad.color2);
    return p;
}

Palette blend(const Palette& a, const Palette& b, float t) {
    Palette p = t < 0.5f ? a : b;
    p.bg = mix(a.bg, b.bg, t), p.side = mix(a.side, b.side, t), p.card = mix(a.card, b.card, t);
    p.border = mix(a.border, b.border, t), p.frame = mix(a.frame, b.frame, t), p.popup = mix(a.popup, b.popup, t);
    p.text = mix(a.text, b.text, t), p.muted = mix(a.muted, b.muted, t), p.logText = mix(a.logText, b.logText, t);
    p.accent = mix(a.accent, b.accent, t), p.accent2 = mix(a.accent2, b.accent2, t), p.accentHi = mix(a.accentHi, b.accentHi, t), p.accentLo = mix(a.accentLo, b.accentLo, t);
    p.accentInk = mix(a.accentInk, b.accentInk, t), p.onAccent = mix(a.onAccent, b.onAccent, t);
    p.second = mix(a.second, b.second, t), p.secondInk = mix(a.secondInk, b.secondInk, t);
    p.ok = mix(a.ok, b.ok, t), p.warn = mix(a.warn, b.warn, t), p.hover = mix(a.hover, b.hover, t);
    p.highlight = mix(a.highlight, b.highlight, t), p.shadow = mix(a.shadow, b.shadow, t);
    p.blob = a.blob + (b.blob - a.blob) * t;
    return p;
}

namespace {

float smooth(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

struct Blob {
    float cx, cy, r;    // pencereye göre (0..1), r: kısa kenara göre
    float k3, k5, ph;   // kenar dalgası (organik hat)
    ImVec4 col;
    float a;
};

unsigned pack_rgba(const ImVec4& c) {
    auto b = [](float v) { return static_cast<unsigned>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
    return b(c.x) | (b(c.y) << 8) | (b(c.z) << 16) | (255u << 24);
}

} // namespace

void backdrop_pixels(int w, int h, const Palette& p, std::vector<unsigned>& out) {
    out.assign(static_cast<std::size_t>(w) * h, 0);
    const float m = static_cast<float>(std::min(w, h));
    const float la = p.blob;  // v6.3 Karbon: lekeler sönük, zemin neredeyse düz karbon siyahı
    const Blob blobs[] = {
        {0.90f, 0.02f, 0.78f, 0.07f, 0.04f, 0.6f, p.accent, 0.17f * la},   // sağ üst: birincil vurgu
        {0.08f, 1.02f, 0.66f, 0.06f, 0.05f, 2.1f, p.second, 0.11f * la},  // sol alt: ikincil vurgu
        {0.62f, 0.78f, 0.30f, 0.09f, 0.03f, 4.0f, p.accent, 0.06f * la},   // ortada küçük, sönük
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            ImVec4 c = p.bg;
            for (const Blob& b : blobs) {
                const float dx = static_cast<float>(x) - b.cx * static_cast<float>(w);
                const float dy = static_cast<float>(y) - b.cy * static_cast<float>(h);
                const float d = std::sqrt(dx * dx + dy * dy), th = std::atan2(dy, dx);
                const float r = b.r * m * (1.f + b.k3 * std::sin(3.f * th + b.ph) + b.k5 * std::sin(5.f * th + b.ph * 1.7f));
                // Yumuşak ama seçilebilen kenar: içte düz renk, kenarda %40'lık bir geçiş.
                const float k = (1.f - smooth(r * 0.6f, r, d)) * b.a;
                c = mix(c, b.col, k);
            }
            out[static_cast<std::size_t>(y) * w + x] = pack_rgba(c);
        }
    }
}

void blur_pixels(std::vector<unsigned>& px, int w, int h, int radius, int passes) {
    if (radius < 1 || w < 2 || h < 2) return;
    std::vector<unsigned> tmp(px.size());
    auto chan = [](unsigned v, int s) { return static_cast<int>((v >> s) & 0xFF); };
    // Kutu bulanıklığı, yatay + dikey, `passes` kez (3 geçiş Gauss'a çok yakın).
    for (int pass = 0; pass < passes; ++pass) {
        for (int dir = 0; dir < 2; ++dir) {
            const int n = dir == 0 ? w : h, lines = dir == 0 ? h : w;
            const float inv = 1.f / static_cast<float>(radius * 2 + 1);
            for (int l = 0; l < lines; ++l) {
                auto at = [&](int i) -> unsigned {
                    i = std::clamp(i, 0, n - 1);
                    return dir == 0 ? px[static_cast<std::size_t>(l) * w + i] : px[static_cast<std::size_t>(i) * w + l];
                };
                int sum[3] = {0, 0, 0};
                for (int i = -radius; i <= radius; ++i)
                    for (int c = 0; c < 3; ++c) sum[c] += chan(at(i), c * 8);
                for (int i = 0; i < n; ++i) {
                    unsigned v = 255u << 24;
                    for (int c = 0; c < 3; ++c) v |= static_cast<unsigned>(static_cast<float>(sum[c]) * inv + 0.5f) << (c * 8);
                    (dir == 0 ? tmp[static_cast<std::size_t>(l) * w + i] : tmp[static_cast<std::size_t>(i) * w + l]) = v;
                    for (int c = 0; c < 3; ++c) sum[c] += chan(at(i + radius + 1), c * 8) - chan(at(i - radius), c * 8);
                }
            }
            px.swap(tmp);
        }
    }
}

} // namespace hl::ui

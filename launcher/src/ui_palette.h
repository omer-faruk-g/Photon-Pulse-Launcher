// ui_palette.h — v5.1/v6.3 görsel kimlik: iki koyu tema (Karbon = v6.3 Pro Client varsayılanı, Sakin Gece) ve vurgu
// renkleri için renk belirteçleri. v5.1'in açık krem "Sıcak Gün Işığı" teması v6.3'te kaldırıldı (Karbon'a taşınır).
// Saf hesap: ImGui bağlamı gerekmez (ImVec4 yalnızca yapı olarak kullanılır), bu yüzden birim testinde de çalışır.
// Palet ImGui'ye ui_theme.cpp'deki theme_apply() ile yazılır. Kontrast WCAG 2.x göreli parlaklık formülüyle hesaplanır.
#pragma once
#include <string>
#include <vector>

#include "imgui.h"

namespace hl::ui {

struct Palette {
    bool   light = false;
    ImVec4 bg, side, card, border, frame, popup;  // zemin ve yüzeyler (alfa: cam saydamlığı)
    ImVec4 text, muted, logText;                  // gövde, ikincil, günlük metni
    ImVec4 accent, accentHi, accentLo;            // birincil vurgu dolgusu ve iki tonu
    ImVec4 accent2;                               // v6.3: vurgu degradesinin bitiş rengi (Aurora: camgöbeği)
    ImVec4 accentInk;                             // birincil vurgunun metin/odak halkası tonu (zeminde >= 4,5:1)
    ImVec4 onAccent;                              // vurgu dolgusu üstündeki yazı
    ImVec4 second, secondInk;                     // ikincil vurgu (terakota) ve metin tonu
    ImVec4 ok, warn;                              // durum renkleri (metin olarak okunur)
    ImVec4 hover;                                 // hover örtüsü (koyu temada beyaz, açık temada kömür, düşük alfa)
    ImVec4 highlight;                             // cam kartın üst kenarındaki ışık çizgisi
    ImVec4 shadow;                                // gölge rengi; w = en koyu katmanın alfası
    float  blob = 1.f;                            // zemin lekelerinin gücü (Karbon'da sönük)
};

struct ThemeDef {
    const char* key;   // launcher.json "theme"
    const char* name;  // T() ile çevrilir (çağıran tarafta)
};
inline constexpr int kThemeCount = 2;
extern const ThemeDef kThemes[kThemeCount];  // 0 carbon (v6.3 varsayılan), 1 obsidian
int theme_index(const std::string& key);     // bilinmeyen (ör. kaldırılan daylight): 0

// Vurgu renkleri (launcher.json "accent"): 0 aurora (v6.3 varsayılanı, zümrüt -> camgöbeği degradesi), 1 sage, sonra
// v3.6'nın dört rengi.
struct AccentDef {
    const char* key;
    const char* name;   // T() ile çevrilir
    ImVec4      color;  // dolgu
    ImVec4      color2; // degrade bitişi (tek renklilerde color ile aynı)
};
inline constexpr int kAccentCount = 6;
extern const AccentDef kAccents[kAccentCount];
int accent_index(const char* key);  // bilinmeyen anahtar: 0 (Aurora)

ImVec4 hex_color(unsigned rgb, float a = 1.f);
ImVec4 mix(const ImVec4& a, const ImVec4& b, float t);
ImVec4 over(const ImVec4& fg, const ImVec4& bg);  // fg'yi opak bg üstüne alfa ile bindirir (sonuç opak)
float  luminance(const ImVec4& c);                // göreli parlaklık (alfa yok sayılır)
float  contrast(const ImVec4& a, const ImVec4& b);  // 1..21
// c'yi bg üstünde en az `ratio` kontrasta ulaşana kadar koyulaştırır (açık zemin) ya da açar (koyu zemin).
ImVec4 ensure_contrast(const ImVec4& c, const ImVec4& bg, float ratio = 4.5f);

Palette make_palette(int theme, int accent);
Palette blend(const Palette& a, const Palette& b, float t);  // tema geçişi (150 ms)

// v5.1 zemin: tema zemini + üç yumuşak organik leke (birincil vurgu, terakota), RGBA8 (R en düşük bayt).
void backdrop_pixels(int w, int h, const Palette& p, std::vector<unsigned>& out);
// Kutu bulanıklığı (yatay + dikey), `passes` kez; 3 geçiş Gauss'a çok yakındır. Alfa 255 yazılır.
void blur_pixels(std::vector<unsigned>& px, int w, int h, int radius, int passes);

} // namespace hl::ui

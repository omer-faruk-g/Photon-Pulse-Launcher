// ui.h — PPL görünümü: v5.1 tema renk belirteçleri, yazı tipleri ve kart/satır yardımcıları (Dear ImGui).
#pragma once
#include "imgui.h"
#include "ui_palette.h"

namespace hl::ui {

struct Fonts {
    ImFont* body = nullptr;
    ImFont* semi = nullptr;
    ImFont* title = nullptr;  // sayfa başlığı (28 px yarı kalın)
    ImFont* large = nullptr;  // 21 px yarı kalın
    ImFont* h2 = nullptr;     // v5.1 kart başlığı (19 px yarı kalın)
};
extern Fonts g_font;

// v5.1 renk belirteçleri: etkin paletten (ui_palette.h) theme_apply() ile yazılır, bu yüzden const değil. Varsayılan
// değerler Sakin Gece + Adaçayı. Sayfalar renkleri yalnızca buradan alır, böylece iki tema da her yerde doğru görünür.
inline bool   kLight = false;                         // Sıcak Gün Işığı etkin
inline ImVec4 kBg(0.094f, 0.102f, 0.125f, 1);         // #181A20
inline ImVec4 kSide(0.110f, 0.118f, 0.145f, 0.78f);   // sol menü camı
inline ImVec4 kCard(0.137f, 0.149f, 0.180f, 0.62f);   // kart camı
inline ImVec4 kBorder(0.957f, 0.945f, 0.918f, 0.09f); // 1 px ince kenarlık
inline ImVec4 kFrame(0.169f, 0.180f, 0.216f, 0.92f);
inline ImVec4 kPopup(0.122f, 0.129f, 0.157f, 0.98f);
inline ImVec4 kText(0.957f, 0.945f, 0.918f, 1);       // #F4F1EA
inline ImVec4 kMuted(0.604f, 0.620f, 0.667f, 1);      // #9A9EAA
inline ImVec4 kLogText(0.788f, 0.776f, 0.749f, 1);
inline ImVec4 kAccent(0.545f, 0.659f, 0.533f, 1);     // #8BA888 adaçayı
inline ImVec4 kAccentHi(0.618f, 0.714f, 0.608f, 1);
inline ImVec4 kAccentLo(0.447f, 0.540f, 0.437f, 1);
inline ImVec4 kAccent2(0.024f, 0.714f, 0.831f, 1);    // v6.3 vurgu degradesinin bitişi (#06B6D4)
inline ImVec4 kAccentInk(0.545f, 0.659f, 0.533f, 1);  // vurgunun metin/odak halkası tonu
inline ImVec4 kOnAccent(0.094f, 0.102f, 0.125f, 1);   // vurgu dolgusu üstündeki yazı
inline ImVec4 kSecond(0.878f, 0.478f, 0.373f, 1);     // #E07A5F terakota
inline ImVec4 kSecondInk(0.878f, 0.478f, 0.373f, 1);
inline ImVec4 kOk(0.561f, 0.812f, 0.624f, 1);
inline ImVec4 kWarn(0.941f, 0.663f, 0.478f, 1);
inline ImVec4 kHover(1, 1, 1, 0.045f);                // hover örtüsü
inline ImVec4 kHighlight(1, 1, 1, 0.07f);             // cam üst kenar ışığı
inline ImVec4 kShadow(0, 0, 0, 0.22f);                // gölge rengi + en koyu alfa

// Tema ve vurgu (launcher.json "theme", "accent"). animate: 150 ms renk geçişi (oyun açıkken ya da hareket azaltılmışsa
// anında). Kayıt çağıranın işi.
void theme_apply(const char* theme, const char* accent, bool animate);
void set_accent(const char* key);  // geçerli temayla, animasyonlu
void theme_tick();                 // her karenin başında: süren renk geçişini ilerletir
const Palette& palette();          // hedef palet (geçiş bitince ekrandaki)
int  theme_current();
// Hareketi azalt (launcher.json "reduceMotion"): sayfa kayması kapanır, yalnızca kısa solma kalır.
void set_reduce_motion(bool on);
bool reduce_motion();
// Metin olarak kullanılacak bir rengi zemin üstünde okunur yapar (açık temada koyulaştırır).
inline ImVec4 readable(const ImVec4& c) { return ensure_contrast(c, kBg, 4.5f); }

constexpr float kSideW = 232.f;   // sol menü genişliği
constexpr float kCardPadX = 24.f; // kart iç boşluğu (v5.1: daha ferah)
constexpr float kCardPadY = 22.f;
constexpr float kLabelW = 230.f;  // ayar satırında etiket sütunu (kart solundan)
constexpr float kCtrlW = 360.f;   // ayar satırında kontrol genişliği

// Yüzeyi öne çıkarır: koyu temada açar, açık temada hafifçe koyulaştırır (hover/aktif tonları).
inline ImVec4 lighten(ImVec4 c, float k) {
    if (kLight) k = -k * 0.9f;
    return ImVec4(c.x + k, c.y + k, c.z + k, c.w);
}
inline ImVec4 with_alpha(ImVec4 c, float a) { return ImVec4(c.x, c.y, c.z, a); }

void load_fonts();
extern float g_fontDensity;  // v7.0: load_fonts'tan önce ayarlanır (macOS Retina: framebuffer / pencere oranı)
void style();  // ui_theme.cpp
void muted_wrapped(const char* text);
void page_header(const char* title, const char* sub);
// Kart: başlık + isteğe bağlı açıklama; h = 0 ise yükseklik içeriğe göre.
void card_begin(const char* id, const char* title, const char* sub = nullptr, float h = 0);
void card_end();
// Ayar satırı: solda etiket, kontrol etiket sütununun sağında başlar.
void row(const char* label);
// Kontrolün altında, kontrol sütununa hizalı soluk açıklama.
void hint(const char* text);
bool accent_button(const char* label, const ImVec2& size);
// Tam sayı kaydırıcı (Ctrl+tık ile yazılabilir) + 1'lik -/+ adımları. commit: dosyaya yazma anı.
bool slider_int_step(const char* id, int* v, int lo, int hi, const char* fmt, bool& commit);

} // namespace hl::ui

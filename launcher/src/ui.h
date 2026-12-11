// ui.h — PPL görünümü: Obsidian Dark tema renkleri, yazı tipleri ve kart/satır yardımcıları (Dear ImGui).
#pragma once
#include "imgui.h"

namespace hl::ui {

struct Fonts {
    ImFont* body = nullptr;
    ImFont* semi = nullptr;
    ImFont* title = nullptr;
    ImFont* large = nullptr;
};
extern Fonts g_font;

// Obsidian Dark zemin + yarı saydam cam paneller (v3.6). Renkler ui_theme.cpp'de; vurgu üçlüsü seçilen renge göre
// set_accent() ile yeniden hesaplanır (bu yüzden const değil).
inline ImVec4 kBg(0.043f, 0.047f, 0.059f, 1);        // #0B0C0F mat obsidyen
inline ImVec4 kSide(0.071f, 0.078f, 0.094f, 0.72f);  // sol menü camı
inline ImVec4 kCard(0.098f, 0.106f, 0.129f, 0.66f);  // kart camı
inline ImVec4 kBorder(1.f, 1.f, 1.f, 0.075f);        // 1 px ince kenarlık
inline ImVec4 kFrame(0.137f, 0.149f, 0.180f, 0.92f);
inline ImVec4 kPopup(0.090f, 0.098f, 0.118f, 0.98f);
inline ImVec4 kText(0.925f, 0.933f, 0.949f, 1);
inline ImVec4 kMuted(0.545f, 0.576f, 0.635f, 1);
inline ImVec4 kLogText(0.710f, 0.737f, 0.780f, 1);
inline ImVec4 kAccent(0.298f, 0.553f, 0.937f, 1);
inline ImVec4 kAccentHi(0.380f, 0.627f, 0.984f, 1);
inline ImVec4 kAccentLo(0.239f, 0.471f, 0.835f, 1);
inline ImVec4 kOk(0.443f, 0.788f, 0.576f, 1);
inline ImVec4 kWarn(0.949f, 0.663f, 0.400f, 1);

// Vurgu renkleri (launcher.json "accent"). Ad metinleri T() ile çevrilir.
struct AccentDef {
    const char* key;
    const char* name;
    ImVec4      color;
};
inline constexpr int kAccentCount = 4;
extern const AccentDef kAccents[kAccentCount];
int  accent_index(const char* key);  // bilinmeyen anahtar: 0 (Photon Mavi)
void set_accent(const char* key);    // kAccent* ve ImGui stil renklerini günceller

constexpr float kSideW = 232.f;   // sol menü genişliği
constexpr float kCardPadX = 22.f; // kart iç boşluğu
constexpr float kLabelW = 230.f;  // ayar satırında etiket sütunu (kart solundan)
constexpr float kCtrlW = 360.f;   // ayar satırında kontrol genişliği

inline ImVec4 lighten(ImVec4 c, float k) { return ImVec4(c.x + k, c.y + k, c.z + k, c.w); }
inline ImVec4 with_alpha(ImVec4 c, float a) { return ImVec4(c.x, c.y, c.z, a); }
ImVec4 mix(const ImVec4& a, const ImVec4& b, float t);

void load_fonts();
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

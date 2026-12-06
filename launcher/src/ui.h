// ui.h — PPL görünümü: koyu slate tema renkleri, yazı tipleri ve kart/satır yardımcıları (Dear ImGui).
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

inline const ImVec4 kBg(0.071f, 0.078f, 0.094f, 1);
inline const ImVec4 kSide(0.094f, 0.102f, 0.122f, 1);
inline const ImVec4 kCard(0.114f, 0.125f, 0.149f, 1);
inline const ImVec4 kBorder(0.176f, 0.192f, 0.227f, 1);
inline const ImVec4 kFrame(0.149f, 0.165f, 0.196f, 1);
inline const ImVec4 kText(0.902f, 0.914f, 0.933f, 1);
inline const ImVec4 kMuted(0.545f, 0.584f, 0.643f, 1);
inline const ImVec4 kLogText(0.710f, 0.737f, 0.780f, 1);
inline const ImVec4 kAccent(0.298f, 0.553f, 0.937f, 1);
inline const ImVec4 kAccentHi(0.380f, 0.627f, 0.984f, 1);
inline const ImVec4 kAccentLo(0.239f, 0.471f, 0.835f, 1);
inline const ImVec4 kOk(0.443f, 0.788f, 0.576f, 1);
inline const ImVec4 kWarn(0.949f, 0.663f, 0.400f, 1);

constexpr float kSideW = 232.f;   // sol menü genişliği
constexpr float kCardPadX = 22.f; // kart iç boşluğu
constexpr float kLabelW = 230.f;  // ayar satırında etiket sütunu (kart solundan)
constexpr float kCtrlW = 360.f;   // ayar satırında kontrol genişliği

inline ImVec4 lighten(ImVec4 c, float k) { return ImVec4(c.x + k, c.y + k, c.z + k, c.w); }

void load_fonts();
void style();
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

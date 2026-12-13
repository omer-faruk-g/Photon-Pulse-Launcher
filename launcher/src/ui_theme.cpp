// ui_theme.cpp — v5.1 tema uygulayıcı: etkin paleti (ui_palette.h) ui.h belirteçlerine ve ImGui stil renklerine yazar,
// tema/vurgu değişiminde 150 ms renk geçişi yapar. Geçiş yalnızca sürerken kare ister. Oyun açıkken (fx::paused) ya da
// hareket azaltılmışken renkler anında değişir.
#include <algorithm>

#include "ui.h"
#include "ui_fx.h"

namespace hl::ui {

namespace {

int     g_theme = 0, g_accent = 0;
Palette g_target = make_palette(0, 0);
Palette g_from = g_target;
double  g_t0 = -1.0;             // geçiş başlangıcı (ImGui zamanı); < 0: geçiş yok
bool    g_reduce = false;
constexpr double kThemeFade = 0.15;  // s

void write_tokens(const Palette& p) {
    kLight = p.light;
    kBg = p.bg, kSide = p.side, kCard = p.card, kBorder = p.border, kFrame = p.frame, kPopup = p.popup;
    kText = p.text, kMuted = p.muted, kLogText = p.logText;
    kAccent = p.accent, kAccentHi = p.accentHi, kAccentLo = p.accentLo, kAccent2 = p.accent2, kAccentInk = p.accentInk, kOnAccent = p.onAccent;
    kSecond = p.second, kSecondInk = p.secondInk, kOk = p.ok, kWarn = p.warn;
    kHover = p.hover, kHighlight = p.highlight, kShadow = p.shadow;
}

void write_style() {
    if (!ImGui::GetCurrentContext()) return;
    ImGuiStyle& s = ImGui::GetStyle();
    s.FrameBorderSize = kLight ? 1.f : 0.f;  // açık temada giriş alanları kenarlıkla ayrılır
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);  // zemin arka plan çizim listesinde (ui_fx backdrop)
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);   // kartlar camı kendisi çizer (ui.cpp card_end)
    c[ImGuiCol_PopupBg] = kPopup;
    c[ImGuiCol_Border] = mix(kBorder, with_alpha(kAccent, kBorder.w), 0.18f);  // vurgu kenarlıkta çok hafif sezilir
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = kFrame;
    c[ImGuiCol_FrameBgHovered] = lighten(kFrame, 0.03f);
    c[ImGuiCol_FrameBgActive] = lighten(kFrame, 0.05f);
    c[ImGuiCol_Button] = lighten(kFrame, 0.02f);
    c[ImGuiCol_ButtonHovered] = lighten(kFrame, 0.06f);
    c[ImGuiCol_ButtonActive] = kFrame;
    c[ImGuiCol_Header] = lighten(kFrame, 0.02f);
    c[ImGuiCol_HeaderHovered] = lighten(kFrame, 0.05f);
    c[ImGuiCol_HeaderActive] = lighten(kFrame, 0.07f);
    c[ImGuiCol_Separator] = kBorder;
    c[ImGuiCol_SeparatorHovered] = kAccent;
    c[ImGuiCol_SeparatorActive] = kAccentHi;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = with_alpha(kText, 0.10f);
    c[ImGuiCol_ScrollbarGrabHovered] = with_alpha(kText, 0.17f);
    c[ImGuiCol_ScrollbarGrabActive] = with_alpha(kText, 0.24f);
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ModalWindowDimBg] = kLight ? ImVec4(0.176f, 0.192f, 0.259f, 0.32f) : ImVec4(0.02f, 0.02f, 0.03f, 0.62f);
    c[ImGuiCol_TableBorderLight] = kBorder;
    c[ImGuiCol_TableBorderStrong] = kBorder;
    c[ImGuiCol_TableRowBgAlt] = with_alpha(kText, 0.025f);
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = kAccentHi;
    c[ImGuiCol_CheckMark] = kAccentInk;
    c[ImGuiCol_TextSelectedBg] = with_alpha(kAccent, 0.35f);
    c[ImGuiCol_NavCursor] = kAccentInk;
    c[ImGuiCol_PlotHistogram] = kAccent;
    c[ImGuiCol_PlotLines] = kAccent;
    c[ImGuiCol_DragDropTarget] = kAccentInk;
}

void apply_now(const Palette& p) {
    write_tokens(p);
    write_style();
    fx::backdrop_invalidate();
}

} // namespace

const Palette& palette() { return g_target; }
int            theme_current() { return g_theme; }
void           set_reduce_motion(bool on) { g_reduce = on; }
bool           reduce_motion() { return g_reduce; }

void theme_apply(const char* theme, const char* accent, bool animate) {
    g_theme = theme_index(theme ? theme : "");
    g_accent = accent_index(accent);
    const Palette next = make_palette(g_theme, g_accent);
    const bool canAnimate = animate && ImGui::GetCurrentContext() && !fx::paused() && !g_reduce;
    if (canAnimate) {
        // Süren bir geçiş varsa ekrandaki karışım yeni başlangıç olur (zıplama yok).
        g_from = g_t0 >= 0 ? blend(g_from, g_target, static_cast<float>((ImGui::GetTime() - g_t0) / kThemeFade)) : g_target;
        g_t0 = ImGui::GetTime();
        g_target = next;
        fx::wake_at(g_t0);
    } else {
        g_target = next, g_t0 = -1.0;
        apply_now(g_target);
    }
}

void set_accent(const char* key) { theme_apply(kThemes[g_theme].key, key, true); }

void theme_tick() {
    if (g_t0 < 0) return;
    const double now = ImGui::GetTime();
    const float t = fx::paused() ? 1.f : static_cast<float>((now - g_t0) / kThemeFade);
    if (t >= 1.f) {
        g_t0 = -1.0;
        apply_now(g_target);
        return;
    }
    apply_now(blend(g_from, g_target, fx::ease_out(std::max(0.f, t))));
    fx::wake_at(now);  // geçiş sürerken her kare
}

void style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    // v5.1 ferah ve yumuşak: kart 18, açılır pencere 20, buton/giriş 12 px köşe, daha geniş boşluklar.
    s.WindowPadding = ImVec2(0, 0);
    s.WindowRounding = 0, s.ChildRounding = 10, s.FrameRounding = 8, s.PopupRounding = 10;  // v6.3 Pro Client: keskin-yuvarlak
    s.GrabRounding = 6, s.ScrollbarRounding = 6, s.TabRounding = 8;
    s.WindowBorderSize = 0, s.ChildBorderSize = 1, s.FrameBorderSize = 0, s.PopupBorderSize = 1;
    s.FramePadding = ImVec2(13, 7), s.ItemSpacing = ImVec2(12, 11), s.ItemInnerSpacing = ImVec2(8, 6);
    s.GrabMinSize = 12, s.ScrollbarSize = 8;
    s.SeparatorTextBorderSize = 1, s.SeparatorTextPadding = ImVec2(0, 6);
    s.AntiAliasedLines = s.AntiAliasedFill = true;
    write_tokens(g_t0 >= 0 ? g_from : g_target);
    write_style();
}

} // namespace hl::ui

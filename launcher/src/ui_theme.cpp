// ui_theme.cpp — v3.6 Obsidian Dark tema: ImGui stil renkleri ve vurgu rengi seçimi (Photon Mavi, Zümrüt, Yakut, Mor).
#include <cstring>

#include "ui.h"

namespace hl::ui {

const AccentDef kAccents[kAccentCount] = {
    {"photon", "Photon Mavi", ImVec4(0.298f, 0.553f, 0.937f, 1)},   // #4C8DEF
    {"emerald", "Zümrüt", ImVec4(0.063f, 0.725f, 0.506f, 1)},       // #10B981
    {"ruby", "Yakut", ImVec4(0.878f, 0.192f, 0.310f, 1)},           // #E0314F
    {"violet", "Mor", ImVec4(0.545f, 0.361f, 0.965f, 1)},           // #8B5CF6
};

ImVec4 mix(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

int accent_index(const char* key) {
    for (int i = 0; i < kAccentCount; ++i)
        if (key && std::strcmp(key, kAccents[i].key) == 0) return i;
    return 0;
}

namespace {

int g_accent = 0;

// Vurguya bağlı stil renkleri (seçim değişince yeniden yazılır).
void apply_accent_colors() {
    ImVec4* c = ImGui::GetStyle().Colors;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = kAccentHi;
    c[ImGuiCol_CheckMark] = kAccentHi;
    c[ImGuiCol_TextSelectedBg] = with_alpha(kAccent, 0.35f);
    c[ImGuiCol_NavCursor] = kAccentHi;
    c[ImGuiCol_PlotHistogram] = kAccent;
    c[ImGuiCol_DragDropTarget] = kAccentHi;
    // Kenarlık vurguya çok hafif yaklaşır: cam panellerin çevresinde renk sezilir ama baskın olmaz.
    c[ImGuiCol_Border] = mix(kBorder, with_alpha(kAccent, kBorder.w), 0.18f);
}

} // namespace

void set_accent(const char* key) {
    g_accent = accent_index(key);
    const ImVec4 a = kAccents[g_accent].color;
    kAccent = a;
    kAccentHi = mix(a, ImVec4(1, 1, 1, 1), 0.16f);
    kAccentLo = mix(a, ImVec4(0, 0, 0, 1), 0.18f);
    if (ImGui::GetCurrentContext()) apply_accent_colors();
}

void style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowPadding = ImVec2(0, 0);
    s.WindowRounding = 0, s.ChildRounding = 12, s.FrameRounding = 7, s.PopupRounding = 10;
    s.GrabRounding = 7, s.ScrollbarRounding = 6, s.TabRounding = 7;
    s.WindowBorderSize = 0, s.ChildBorderSize = 1, s.FrameBorderSize = 0, s.PopupBorderSize = 1;
    s.FramePadding = ImVec2(12, 7), s.ItemSpacing = ImVec2(10, 10), s.ItemInnerSpacing = ImVec2(8, 6);
    s.GrabMinSize = 12, s.ScrollbarSize = 8;
    s.SeparatorTextBorderSize = 1, s.SeparatorTextPadding = ImVec2(0, 6);
    s.AntiAliasedLines = s.AntiAliasedFill = true;
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);  // zemin arka plan çizim listesinde (ui_fx backdrop)
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);  // kartlar camı kendisi çizer (ui.cpp card_end)
    c[ImGuiCol_PopupBg] = kPopup;
    c[ImGuiCol_Border] = kBorder;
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
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.08f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1, 1, 1, 0.14f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(1, 1, 1, 0.20f);
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.02f, 0.03f, 0.62f);
    c[ImGuiCol_TableBorderLight] = kBorder;
    c[ImGuiCol_TableBorderStrong] = kBorder;
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.02f);
    apply_accent_colors();
}

} // namespace hl::ui

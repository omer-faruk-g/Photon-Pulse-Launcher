// ui.cpp — PPL tema ve yerleşim yardımcıları (ui.h).
#include "ui.h"

#include <filesystem>
#include <initializer_list>
#include <system_error>

namespace fs = std::filesystem;

namespace hl::ui {

Fonts g_font;

namespace {
ImFont* add_font(std::initializer_list<const char*> paths, float size) {
    // Latin (Türkçe, Latin Genişletilmiş A/B, Vietnamca) + Yunan + Kiril + noktalama (arayüz dilleri: i18n.cpp kLangs).
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x024F, 0x0300, 0x036F, 0x0370, 0x03FF, 0x0400, 0x052F,
                                     0x1E00, 0x1EFF, 0x2010, 0x205E, 0x20AC, 0x20AC, 0};
    for (const char* f : paths) {
        std::error_code ec;
        if (fs::exists(f, ec))
            if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(f, size, nullptr, ranges)) return font;
    }
    return nullptr;
}

} // namespace

void load_fonts() {
    const auto regular = {"C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                          "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf"};
    const auto semibold = {"C:/Windows/Fonts/seguisb.ttf", "C:/Windows/Fonts/segoeui.ttf",
                           "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                           "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"};
    g_font.body = add_font(regular, 17.f);  // ilk eklenen yazı tipi varsayılandır
    if (!g_font.body) g_font.body = ImGui::GetIO().Fonts->AddFontDefault();
    g_font.semi = add_font(semibold, 17.f);
    g_font.large = add_font(semibold, 21.f);
    g_font.title = add_font(semibold, 27.f);
    for (ImFont** f : {&g_font.semi, &g_font.large, &g_font.title})
        if (!*f) *f = g_font.body;
}

void style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowPadding = ImVec2(0, 0);
    s.WindowRounding = 0, s.ChildRounding = 10, s.FrameRounding = 6, s.PopupRounding = 8;
    s.GrabRounding = 6, s.ScrollbarRounding = 6, s.TabRounding = 6;
    s.WindowBorderSize = 0, s.ChildBorderSize = 1, s.FrameBorderSize = 0, s.PopupBorderSize = 1;
    s.FramePadding = ImVec2(12, 7), s.ItemSpacing = ImVec2(10, 10), s.ItemInnerSpacing = ImVec2(8, 6);
    s.GrabMinSize = 12, s.ScrollbarSize = 10;
    s.SeparatorTextBorderSize = 1, s.SeparatorTextPadding = ImVec2(0, 6);
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = kBg;
    c[ImGuiCol_ChildBg] = kCard;
    c[ImGuiCol_PopupBg] = kCard;
    c[ImGuiCol_Border] = kBorder;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = kFrame;
    c[ImGuiCol_FrameBgHovered] = lighten(kFrame, 0.03f);
    c[ImGuiCol_FrameBgActive] = lighten(kFrame, 0.05f);
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = kAccentHi;
    c[ImGuiCol_CheckMark] = kAccentHi;
    c[ImGuiCol_Button] = lighten(kFrame, 0.02f);
    c[ImGuiCol_ButtonHovered] = lighten(kFrame, 0.06f);
    c[ImGuiCol_ButtonActive] = kFrame;
    c[ImGuiCol_Header] = lighten(kFrame, 0.02f);
    c[ImGuiCol_HeaderHovered] = lighten(kFrame, 0.05f);
    c[ImGuiCol_HeaderActive] = lighten(kFrame, 0.07f);
    c[ImGuiCol_Separator] = kBorder;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = lighten(kFrame, 0.04f);
    c[ImGuiCol_ScrollbarGrabHovered] = lighten(kFrame, 0.08f);
    c[ImGuiCol_ScrollbarGrabActive] = lighten(kFrame, 0.10f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.35f);
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
}

void muted_wrapped(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void page_header(const char* title, const char* sub) {
    ImGui::PushFont(g_font.title);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    muted_wrapped(sub);
    ImGui::Dummy(ImVec2(0, 8));
}

void card_begin(const char* id, const char* title, const char* sub, float h) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kCardPadX, 18));
    ImGui::BeginChild(id, ImVec2(0, h),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding |
                          (h > 0 ? 0 : ImGuiChildFlags_AutoResizeY));
    ImGui::PopStyleVar();
    if (title) {
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
    }
    if (sub) muted_wrapped(sub);
    if (title || sub) ImGui::Dummy(ImVec2(0, 2));
}
void card_end() {
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(0, 4));
}

void row(const char* label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(kLabelW);
}
void hint(const char* text) {
    ImGui::Indent(kLabelW - kCardPadX);
    muted_wrapped(text);
    ImGui::Unindent(kLabelW - kCardPadX);
}

bool accent_button(const char* label, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHi);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentLo);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

bool slider_int_step(const char* id, int* v, int lo, int hi, const char* fmt, bool& commit) {
    ImGui::PushID(id);
    const float bw = ImGui::GetFrameHeight(), gap = ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::SetNextItemWidth(kCtrlW - 2 * (bw + gap));
    bool changed = ImGui::SliderInt("##v", v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp);
    commit = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SameLine(0, gap);
    if (ImGui::Button("-", ImVec2(bw, bw)) && *v > lo) --*v, changed = commit = true;
    ImGui::SameLine(0, gap);
    if (ImGui::Button("+", ImVec2(bw, bw)) && *v < hi) ++*v, changed = commit = true;
    ImGui::PopID();
    return changed;
}

} // namespace hl::ui

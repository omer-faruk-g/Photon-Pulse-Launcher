// ui.cpp — PPL tema ve yerleşim yardımcıları (ui.h).
#include "ui.h"

#include "imgui_internal.h"  // GetCurrentWindowRead (kart kimliği)
#include "ui_fx.h"

#include <filesystem>
#include <initializer_list>
#include <system_error>

namespace fs = std::filesystem;

namespace hl::ui {

Fonts g_font;
float g_fontDensity = 1.0f;

namespace {
ImFont* add_font(std::initializer_list<const char*> paths, float size) {
    // Latin (Türkçe, Latin Genişletilmiş A/B, Vietnamca) + Yunan + Kiril + noktalama (arayüz dilleri: i18n.cpp kLangs).
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x024F, 0x0300, 0x036F, 0x0370, 0x03FF, 0x0400, 0x052F,
                                     0x1E00, 0x1EFF, 0x2010, 0x205E, 0x20AC, 0x20AC, 0};
    for (const char* f : paths) {
        std::error_code ec;
        if (fs::exists(f, ec)) {
            ImFontConfig cfg;
            cfg.RasterizerDensity = g_fontDensity;  // v7.0: Retina'da glifler 2x çözünürlükte (bulanık yazı olmaz)
            if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(f, size, &cfg, ranges)) return font;
        }
    }
    return nullptr;
}

} // namespace

void load_fonts() {
    // v7.0 macOS: Supplemental/Arial (macOS 10.15+ her kurulumda var; SF Pro değişken yazı tipi, stb onu tam okuyamaz).
    const auto regular = {"C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                          "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf",
                          "/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf"};
    const auto semibold = {"C:/Windows/Fonts/seguisb.ttf", "C:/Windows/Fonts/segoeui.ttf",
                           "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                           "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
                           "/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/Library/Fonts/Arial Bold.ttf"};
    g_font.body = add_font(regular, 17.f);  // ilk eklenen yazı tipi varsayılandır
    if (!g_font.body) g_font.body = ImGui::GetIO().Fonts->AddFontDefault();
    g_font.semi = add_font(semibold, 17.f);
    g_font.large = add_font(semibold, 21.f);
    g_font.title = add_font(semibold, 28.f);
    g_font.h2 = add_font(semibold, 19.f);
    for (ImFont** f : {&g_font.semi, &g_font.large, &g_font.title, &g_font.h2})
        if (!*f) *f = g_font.body;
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
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4);  // başlık ile alt başlık bir blok gibi okunsun
    muted_wrapped(sub);
    ImGui::Dummy(ImVec2(0, 14));
}

// Kart: cam panel + yumuşak gölge (v3.6). Çocuk pencerenin kendi zemini saydamdır; dolgu, kenarlık ve gölge card_end'de
// üst pencerenin çizim listesine yazılır ve ImGui çocuk pencereleri üst pencereden sonra çizdiği için içeriğin altında kalır.
void card_begin(const char* id, const char* title, const char* sub, float h) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kCardPadX, kCardPadY));
    ImGui::BeginChild(id, ImVec2(0, h), ImGuiChildFlags_AlwaysUseWindowPadding | (h > 0 ? 0 : ImGuiChildFlags_AutoResizeY));
    ImGui::PopStyleVar();
    if (title) {
        ImGui::PushFont(g_font.h2);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
    }
    if (sub) {
        if (title) ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 4);
        muted_wrapped(sub);
    }
    if (title || sub) ImGui::Dummy(ImVec2(0, 6));
}
void card_end() {
    const ImGuiID id = ImGui::GetCurrentWindowRead() ? ImGui::GetID("##kart") : 0;
    ImGui::EndChild();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const bool hov = ImGui::IsMouseHoveringRect(a, b) &&
                     ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const float h = fx::tween(id, hov ? 1.f : 0.f, 10.f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rr = ImGui::GetStyle().ChildRounding;
    fx::shadow(dl, a, b, rr, h * 0.6f);
    fx::glass(dl, a, b, rr, h * 0.45f);
    ImGui::Dummy(ImVec2(0, 6));  // v5.1: kartlar arası nefes payı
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

bool accent_button(const char* label, const ImVec2& size) { return fx::button(label, size, true); }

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

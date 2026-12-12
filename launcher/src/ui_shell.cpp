// ui_shell.cpp — v3.6/v5.1 ana çerçeve (ui_shell.h): sol menü, 150 ms sayfa geçişi, Ayarlar alt sekmeleri, karşılama.
#include "ui_shell.h"

#include <cmath>

#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;

namespace {

struct Section {
    const char* name;  // T() ile çevrilir
    Icon        icon;
    void (*page)(App&);
};

void page_settings_root(App& a);

const Section kSections[] = {
    {"Ana Ekran", Icon::Home, page_play},
    {"Modlar", Icon::Mods, page_mods},
    {"Katalog Pazarı", Icon::Catalog, page_market},
    {"Görünüm", Icon::Appearance, page_look},
    {"Arkadaşlar", Icon::Friends, page_friends},
    {"Ayarlar", Icon::Settings, page_settings_root},
};
constexpr int kSectionCount = static_cast<int>(sizeof(kSections) / sizeof(kSections[0]));
constexpr int kSettings = kSectionCount - 1;

const char* section_name(int i) {
    switch (i) {  // T("...") düz metin olmalı (tools/gen_i18n.cmake toplar)
    case 0: return T("Ana Ekran");
    case 1: return T("Modlar");
    case 2: return T("Katalog Pazarı");
    case 3: return T("Görünüm");
    case 4: return T("Arkadaşlar");
    default: return T("Ayarlar");
    }
}

Shell* g_shell = nullptr;

// ---- Ayarlar alt sekmeleri: kayan vurgulu bölmeli seçici ----
const char* sub_name(int i) {
    switch (i) {
    case 0: return T("Genel");
    case 1: return T("Hesaplar");
    default: return T("Performans");
    }
}
constexpr Icon kSubIcon[] = {Icon::Settings, Icon::Account, Icon::Performance};
constexpr int kSubCount = 3;

void page_settings_root(App& a) {
    int sel = g_shell->sub;
    const char* names[kSubCount] = {sub_name(0), sub_name(1), sub_name(2)};
    fx::segmented("##ayarsekme", names, kSubIcon, kSubCount, sel);
    if (sel != g_shell->sub) g_shell->sub = sel, g_shell->from = g_shell->section, g_shell->at = ImGui::GetTime();
    switch (g_shell->sub) {
    case 0: page_settings(a); break;
    case 1: page_accounts(a); break;
    default: page_perf(a); break;
    }
}

// ---- Sol menü ----
void logo(ImDrawList* dl, ImVec2 c, float r) {
    // Photon Pulse işareti: vurgu halkası + içinde nabız çizgisi.
    dl->AddCircleFilled(c, r, ImGui::GetColorU32(with_alpha(kAccent, 0.16f)));
    dl->AddCircle(c, r, ImGui::GetColorU32(kAccent), 0, 1.8f);
    const float k = r / 10.f;
    const ImVec2 pts[] = {{c.x - 7 * k, c.y}, {c.x - 3 * k, c.y}, {c.x - 1 * k, c.y - 5 * k}, {c.x + 1.5f * k, c.y + 5 * k},
                          {c.x + 3.5f * k, c.y}, {c.x + 7 * k, c.y}};
    dl->AddPolyline(pts, 6, ImGui::GetColorU32(kAccentHi), ImDrawFlags_None, 1.8f);
}

bool nav_item(int i, bool selected, ImVec2& outMin, ImVec2& outMax) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 44.f;
    ImGui::PushID(i);
    const bool pressed = ImGui::InvisibleButton("##nav", ImVec2(w, h));
    ImGui::PopID();
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float t = fx::tween(ImGui::GetItemID(), hov && !selected ? 1.f : 0.f);
    if (t > 0.01f) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(with_alpha(kHover, kHover.w * t)), 12.f);
    fx::focus_ring(dl, p, ImVec2(p.x + w, p.y + h), 12.f);
    const ImVec4 tc = selected ? kText : mix(kMuted, kText, t);
    const float icon = 18.f, dx = 3.f * t;  // hover: içerik hafifçe sağa kayar
    draw_icon(dl, kSections[i].icon, ImVec2(p.x + 20 + icon * 0.5f + dx, p.y + h * 0.5f), icon,
              ImGui::GetColorU32(selected ? (kLight ? kAccentInk : kAccentHi) : tc));
    const char* label = section_name(i);
    const float th = ImGui::GetTextLineHeight();
    dl->AddText(ImVec2(p.x + 20 + icon + 14 + dx, p.y + (h - th) * 0.5f), ImGui::GetColorU32(tc), label);
    outMin = p, outMax = ImVec2(p.x + w, p.y + h);
    return pressed;
}

void sidebar(App& a, Shell& s) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSide);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 24));
    ImGui::BeginChild("##yan", ImVec2(kSideW, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Başlık: vektör logo + ad + sürüm
    const ImVec2 lp = ImGui::GetCursorScreenPos();
    logo(dl, ImVec2(lp.x + 22, lp.y + 22), 17.f);
    ImGui::SetCursorScreenPos(ImVec2(lp.x + 52, lp.y + 2));
    ImGui::BeginGroup();
    ImGui::PushFont(g_font.large);
    ImGui::TextUnformatted("Photon Pulse");
    ImGui::PopFont();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 8);
    ImGui::TextDisabled("Launcher  %s", hl::kLauncherVersion);
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 20));

    // Gezinme: seçili gösterge (arka zemin + vurgu çubuğu) yeni bölüme kayarak gider.
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4));
    float selY = 0, selH = 0, x0 = 0, x1 = 0;
    for (int i = 0; i < kSectionCount; ++i) {
        ImVec2 mn, mx;
        if (nav_item(i, s.section == i, mn, mx) && s.section != i) s.from = s.section, s.section = i, s.at = ImGui::GetTime();
        if (s.section == i) selY = mn.y, selH = mx.y - mn.y;
        x0 = mn.x, x1 = mx.x;
    }
    ImGui::PopStyleVar();
    dl->ChannelsSetCurrent(0);
    const float y = fx::tween("##navy", selY, 15.f);
    fx::glass(dl, ImVec2(x0, y), ImVec2(x1, y + selH), 12.f, 0.25f, with_alpha(kCard, kLight ? 0.95f : 0.9f));
    dl->AddRectFilled(ImVec2(x0, y + 12), ImVec2(x0 + 3, y + selH - 12), ImGui::GetColorU32(kLight ? kAccentInk : kAccent), 2.f);
    dl->ChannelsMerge();

    // Alt bilgi: oyuncu, oyun ve modpack durumu
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 24 - lh * 3.4f);
    const ImVec2 fp = ImGui::GetCursorScreenPos();
    dl->AddLine(ImVec2(fp.x, fp.y - 10), ImVec2(fp.x + ImGui::GetContentRegionAvail().x, fp.y - 10), ImGui::GetColorU32(kBorder));
    ImGui::Indent(4);
    icon_inline(Icon::Account, ImGui::GetColorU32(kMuted));
    ImGui::SameLine(0, 8);
    ImGui::TextUnformatted(a.cfg.username.c_str());
    if (const Account* acc = a.accs.active_account(); acc && acc->type != AccType::Offline) {
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", T(acc_type_label(acc->type)));
    }
    const PackStatus& st = a.pack;
    const bool up = (a.watch.running() > 0);
    const ImVec4 dot = up ? kAccentHi : !st.hasManifest && st.err.empty() ? kMuted : st.clean() ? kOk : kWarn;
    const char* text = up                                  ? T("Oyun açık: launcher duraklatıldı")
                       : !st.hasManifest && st.err.empty() ? T("Modpack kilidi kurulu değil")
                       : st.clean()                        ? T("Modpack doğrulandı")
                                                           : T("Modpack onarım gerekiyor");
    const ImVec2 dp = ImGui::GetCursorScreenPos();
    dl->AddCircleFilled(ImVec2(dp.x + 8, dp.y + ImGui::GetTextLineHeight() * 0.5f), 3.5f, ImGui::GetColorU32(dot));
    ImGui::SetCursorScreenPos(ImVec2(dp.x + 26, dp.y));
    ImGui::PushTextWrapPos(ImGui::GetWindowWidth() - 14);
    ImGui::TextColored(up || st.clean() ? kText : dot, "%s", text);
    ImGui::PopTextWrapPos();
    ImGui::Unindent(4);
    ImGui::EndChild();
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(mx.x - 1, mn.y), ImVec2(mx.x - 1, mx.y), ImGui::GetColorU32(kBorder));
}

} // namespace

void shell_select_shot(Shell& s, int shotTab) {
    static const int kSec[] = {0, 3, kSettings, kSettings, 1, kSettings, 4, 2};
    static const int kSub[] = {0, 0, 0, 2, 0, 1, 0, 0};
    const int t = shotTab < 0 ? 0 : shotTab > 7 ? 7 : shotTab;
    s.section = kSec[t], s.sub = kSub[t];
}

void shell_pulse() {
    if (g_shell) g_shell->from = g_shell->section, g_shell->at = ImGui::GetTime();
}

void shell_draw(App& a, Shell& s, bool instant) {
    g_shell = &s;
    theme_tick();  // v5.1: süren tema/vurgu renk geçişi
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    fx::backdrop(ImGui::GetBackgroundDrawList(), vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y));
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##ana", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse |
                                     ImGuiWindowFlags_NoBackground);
    sidebar(a, s);
    ImGui::SameLine(0, 0);

    // v5.1 sayfa geçişi: 150 ms ease-out solma + 8 px yönlü kayma (aşağıdaki bölüme geçerken içerik sağdan gelir).
    // Alt sekme ve kategori değişiminde yön yoktur: içerik 8 px aşağıdan yükselir. "Hareketi azalt": yalnızca solma.
    const float ease = instant ? 1.f : fx::progress(s.at, fx::kFade);
    const float dir = s.section > s.from ? 1.f : s.section < s.from ? -1.f : 0.f;
    const float slide = reduce_motion() ? 0.f : 8.f * (1.f - ease);
    const float dx = slide * dir, dy = dir == 0 ? slide : 0.f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.0f + ease);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(40, 32));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + dx);
    ImGui::BeginChild("##icerik", ImVec2(ImGui::GetContentRegionAvail().x - dx, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy);
    kSections[s.section].page(a);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    welcome_draw(a);  // v5.1: ilk açılış karşılama sihirbazı (tam pencere)
    unlock_popup(a);  // OYNA: kilitli hesap şifresi (hangi sayfada olursa olsun)
    vt_popup(a);      // OYNA: Modrinth'te doğrulanmamış mod sorusu
    crash_popup(a);   // v3.3: oyun çöktüyse çökme doktoru
    ImGui::End();
}

} // namespace hl

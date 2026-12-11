// ui_shell.cpp — v3.6 ana çerçeve (ui_shell.h): sol menü, sayfa geçişi, Ayarlar alt sekmeleri.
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
    case 2: return T("Görünüm");
    case 3: return T("Arkadaşlar");
    default: return T("Ayarlar");
    }
}

Shell* g_shell = nullptr;
constexpr float kTransition = 0.22f;  // s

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

void segmented(int& sel) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float h = 40.f, pad = 4.f, icon = 16.f;
    float w[kSubCount], total = pad * 2;
    for (int i = 0; i < kSubCount; ++i) total += w[i] = ImGui::CalcTextSize(sub_name(i)).x + icon + 8 + 36;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    fx::glass(dl, p, ImVec2(p.x + total, p.y + h), 10.f, 0.f, kSide);
    // Kayan seçili zemin: hedef sekmenin x konumuna ease-out ile gider.
    float x = p.x + pad, selX = x, selW = w[0];
    for (int i = 0; i < kSubCount; ++i) {
        if (i == sel) selX = x, selW = w[i];
        x += w[i];
    }
    const float ax = fx::tween("##segx", selX, 16.f), aw = fx::tween("##segw", selW, 16.f);
    dl->AddRectFilled(ImVec2(ax, p.y + pad), ImVec2(ax + aw, p.y + h - pad), ImGui::GetColorU32(with_alpha(kAccent, 0.22f)), 7.f);
    dl->AddRect(ImVec2(ax, p.y + pad), ImVec2(ax + aw, p.y + h - pad), ImGui::GetColorU32(with_alpha(kAccent, 0.55f)), 7.f);
    x = p.x + pad;
    for (int i = 0; i < kSubCount; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + pad));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##sub", ImVec2(w[i], h - pad * 2))) sel = i;
        ImGui::PopID();
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImU32 c = ImGui::GetColorU32(i == sel ? kText : hov ? mix(kMuted, kText, 0.6f) : kMuted);
        const float cy = p.y + h * 0.5f, tx = x + 18 + icon + 8;
        draw_icon(dl, kSubIcon[i], ImVec2(x + 18 + icon * 0.5f, cy), icon, c);
        dl->AddText(ImVec2(tx, cy - ImGui::GetTextLineHeight() * 0.5f), c, sub_name(i));
        x += w[i];
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + st.ItemSpacing.y + 8));
    ImGui::Dummy(ImVec2(0, 0));
}

void page_settings_root(App& a) {
    int sel = g_shell->sub;
    segmented(sel);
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
    if (t > 0.01f) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(ImVec4(1, 1, 1, 0.035f * t)), 10.f);
    const ImVec4 tc = selected ? kText : mix(kMuted, kText, t);
    const float icon = 18.f, dx = 3.f * t;  // hover: içerik hafifçe sağa kayar
    draw_icon(dl, kSections[i].icon, ImVec2(p.x + 20 + icon * 0.5f + dx, p.y + h * 0.5f), icon,
              ImGui::GetColorU32(selected ? kAccentHi : tc));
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
    fx::glass(dl, ImVec2(x0, y), ImVec2(x1, y + selH), 10.f, 0.25f, with_alpha(kCard, 0.9f));
    dl->AddRectFilled(ImVec2(x0, y + 12), ImVec2(x0 + 3, y + selH - 12), ImGui::GetColorU32(kAccent), 2.f);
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
    static const int kSec[] = {0, 2, kSettings, kSettings, 1, kSettings, 3};
    static const int kSub[] = {0, 0, 0, 2, 0, 1, 0};
    const int t = shotTab < 0 ? 0 : shotTab > 6 ? 6 : shotTab;
    s.section = kSec[t], s.sub = kSub[t];
}

void shell_draw(App& a, Shell& s, bool instant) {
    g_shell = &s;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    fx::backdrop(ImGui::GetBackgroundDrawList(), vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y));
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##ana", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse |
                                     ImGuiWindowFlags_NoBackground);
    sidebar(a, s);
    ImGui::SameLine(0, 0);

    // Sayfa geçişi: 220 ms ease-out solma + yönlü kayma (aşağıdaki bölüme geçerken içerik sağdan gelir).
    const double now = ImGui::GetTime();
    float t = instant || fx::paused() ? 1.f : static_cast<float>((now - s.at) / kTransition);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float ease = fx::ease_out(t);
    if (t < 1.f) fx::wake_at(now);  // geçiş sürerken her kare çizilir
    const float dir = s.section > s.from ? 1.f : s.section < s.from ? -1.f : 0.f;
    const float dx = 22.f * dir * (1.f - ease), dy = dir == 0 ? 8.f * (1.f - ease) : 0.f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.0f + ease);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(40, 32));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + dx);
    ImGui::BeginChild("##icerik", ImVec2(ImGui::GetContentRegionAvail().x - dx, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy);
    kSections[s.section].page(a);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    unlock_popup(a);  // OYNA: kilitli hesap şifresi (hangi sayfada olursa olsun)
    vt_popup(a);      // OYNA: Modrinth'te doğrulanmamış mod sorusu
    crash_popup(a);   // v3.3: oyun çöktüyse çökme doktoru
    ImGui::End();
}

} // namespace hl

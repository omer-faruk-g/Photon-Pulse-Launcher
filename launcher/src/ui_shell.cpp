// ui_shell.cpp — v6.3 Pro Client ana çerçevesi (ui_shell.h).
#include "ui_shell.h"

#include <cmath>

#include "imgui_internal.h"
#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;

void page_lan(App& a);  // page_lan.cpp: Fair-Play anahtarı + arkadaşlar ve LAN paylaşımı

namespace {

struct Section {
    const char* name;  // T() ile çevrilir (section_name)
    Icon        icon;
    void (*page)(App&);
    bool        catbar;  // içerik üstünde kategori çubuğu
};

void page_settings_root(App& a);


const Section kSections[] = {
    {"Oyna", Icon::Play, page_play, true},
    {"Modlar", Icon::Mods, page_mods, true},
    {"Katalog Pazarı", Icon::Catalog, page_market, false},
    {"Görünüm", Icon::Appearance, page_look, false},
    {"LAN ve Fair-Play", Icon::Lan, page_lan, true},
    {"Performans", Icon::Performance, page_perf, true},
    {"Güvenlik (PPLG)", Icon::Guard, page_guard, false},
    {"Galeri ve Dünyalar", Icon::Image, page_media, true},  // v7.4 ekran görüntüleri + dünya yöneticisi
    {"Müzik", Icon::Music, page_music, false},  // v7.3 Müzik Merkezi
    {"Ayarlar", Icon::Settings, page_settings_root, false},
};
constexpr int kSectionCount = static_cast<int>(sizeof(kSections) / sizeof(kSections[0]));
constexpr int kSettings = kSectionCount - 1;
constexpr float kNavW = 76.f;
constexpr int   kMusic = kSectionCount - 2;
constexpr float kBarH = 64.f;  // v7.3 mini oynatıcı barı

const char* section_name(int i) {
    switch (i) {  // T("...") düz metin olmalı (tools/gen_i18n.cmake toplar)
    case 0: return T("Oyna");
    case 1: return T("Modlar");
    case 2: return T("Katalog Pazarı");
    case 3: return T("Görünüm");
    case 4: return T("LAN ve Fair-Play");
    case 5: return T("Performans");
    case 6: return T("Güvenlik (PPLG)");
    case 7: return T("Müzik");
    default: return T("Ayarlar");
    }
}

Shell* g_shell = nullptr;

// ---- Ayarlar alt sekmeleri ----
const char* sub_name(int i) { return i == 0 ? T("Genel") : T("Hesaplar"); }
constexpr Icon kSubIcon[] = {Icon::Settings, Icon::Account};
constexpr int kSubCount = 2;

void page_settings_root(App& a) {
    int sel = g_shell->sub;
    const char* names[kSubCount] = {sub_name(0), sub_name(1)};
    fx::segmented("##ayarsekme", names, kSubIcon, kSubCount, sel);
    if (sel != g_shell->sub) g_shell->sub = sel, g_shell->from = g_shell->section, g_shell->at = ImGui::GetTime();
    if (g_shell->sub == 0) page_settings(a);
    else page_accounts(a);
}

void go(Shell& s, int section, int sub = -1) {
    if (s.section != section) s.from = s.section, s.section = section, s.at = ImGui::GetTime();
    if (sub >= 0) s.sub = sub;
}

// ---- Logo ----
void logo(ImDrawList* dl, ImVec2 c, float r) {
    // Photon Pulse işareti: degrade halka + içinde nabız çizgisi.
    dl->AddCircleFilled(c, r, ImGui::GetColorU32(with_alpha(kAccent, 0.14f)));
    dl->AddCircle(c, r, ImGui::GetColorU32(mix(kAccent, kAccent2, 0.5f)), 0, 1.8f);
    const float k = r / 10.f;
    const ImVec2 pts[] = {{c.x - 7 * k, c.y}, {c.x - 3 * k, c.y}, {c.x - 1 * k, c.y - 5 * k}, {c.x + 1.5f * k, c.y + 5 * k},
                          {c.x + 3.5f * k, c.y}, {c.x + 7 * k, c.y}};
    dl->AddPolyline(pts, 6, ImGui::GetColorU32(kAccentHi), ImDrawFlags_None, 1.8f);
}

// Üzerine gelince ikonun sağında beliren etiket hapı (ön plan çizim listesi: içerik kartlarının üstünde kalır).
void nav_label(ImVec2 itemMin, ImVec2 itemMax, const char* text, float t) {
    if (t < 0.02f) return;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float x = itemMax.x + 8 + 6 * (1.f - t), y = (itemMin.y + itemMax.y) * 0.5f;
    const ImVec2 a(x, y - ts.y * 0.5f - 8), b(x + ts.x + 24, y + ts.y * 0.5f + 8);
    fg->AddRectFilled(a, b, ImGui::GetColorU32(with_alpha(kPopup, 0.98f * t)), 8.f);
    fg->AddRect(a, b, ImGui::GetColorU32(with_alpha(kBorder, kBorder.w * 2 * t)), 8.f);
    fg->AddText(ImVec2(a.x + 12, y - ts.y * 0.5f), ImGui::GetColorU32(with_alpha(kText, t)), text);
}

bool nav_item(int i, bool selected, ImVec2& outMin, ImVec2& outMax) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = 50.f;
    ImGui::PushID(i);
    const bool pressed = ImGui::InvisibleButton("##nav", ImVec2(w, h));
    ImGui::PopID();
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float t = fx::tween(ImGui::GetItemID(), hov ? 1.f : 0.f);
    if (t > 0.01f && !selected) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(with_alpha(kHover, kHover.w * t)), 10.f);
    fx::focus_ring(dl, p, ImVec2(p.x + w, p.y + h), 10.f);
    const ImVec4 tc = selected ? kText : mix(kMuted, kText, t);
    draw_icon(dl, kSections[i].icon, ImVec2(p.x + w * 0.5f, p.y + h * 0.5f), 22.f, ImGui::GetColorU32(selected ? kAccentHi : tc));
    nav_label(p, ImVec2(p.x + w, p.y + h), section_name(i), t);
    outMin = p, outMax = ImVec2(p.x + w, p.y + h);
    return pressed;
}

// En alttaki hesap kutusu: baş harfli yuvarlak + durum noktası; tıklayınca Ayarlar > Hesaplar.
void account_box(App& a, Shell& s) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = ImGui::GetContentRegionAvail().x, h = 56.f;
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - h - 18);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##hesapkutu", ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float t = fx::tween(ImGui::GetItemID(), hov ? 1.f : 0.f);
    dl->AddLine(ImVec2(p.x + 10, p.y - 8), ImVec2(p.x + w - 10, p.y - 8), ImGui::GetColorU32(kBorder));
    const ImVec2 c(p.x + w * 0.5f, p.y + h * 0.5f);
    const int v0 = dl->VtxBuffer.Size;
    dl->AddCircleFilled(c, 19.f, IM_COL32_WHITE, 40);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ImVec2(c.x - 19, c.y - 19), ImVec2(c.x + 19, c.y + 19),
                                                  ImGui::GetColorU32(kAccent), ImGui::GetColorU32(kAccent2));
    const std::string& n = a.cfg.username;
    const char initial[2] = {n.empty() ? '?' : static_cast<char>(std::toupper(static_cast<unsigned char>(n[0]))), 0};
    ImGui::PushFont(g_font.semi);
    const ImVec2 ts = ImGui::CalcTextSize(initial);
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), ImGui::GetColorU32(kOnAccent), initial);
    ImGui::PopFont();
    const PackStatus& st = a.pack;
    const bool up = a.watch.running() > 0;
    const ImVec4 dot = up ? kAccent2 : !st.hasManifest && st.err.empty() ? kMuted : st.clean() ? kOk : kWarn;
    dl->AddCircleFilled(ImVec2(c.x + 14, c.y + 14), 5.5f, ImGui::GetColorU32(kSide));
    dl->AddCircleFilled(ImVec2(c.x + 14, c.y + 14), 4.f, ImGui::GetColorU32(dot));
    std::string label = n;
    if (const Account* acc = a.accs.active_account(); acc && acc->type != AccType::Offline)
        label += std::string("  (") + T(acc_type_label(acc->type)) + ")";
    label += std::string("\n") + (up ? T("Oyun açık: launcher duraklatıldı")
                                  : !st.hasManifest && st.err.empty() ? T("Modpack kilidi kurulu değil")
                                  : st.clean()                        ? T("Modpack doğrulandı")
                                                                      : T("Modpack onarım gerekiyor"));
    nav_label(p, ImVec2(p.x + w, p.y + h), label.c_str(), t);
    if (pressed) go(s, kSettings, 1);
}

void sidebar(App& a, Shell& s) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kSide);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 18));
    ImGui::BeginChild("##yan", ImVec2(kNavW, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 lp = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::InvisibleButton("##logo", ImVec2(w, 44));
    logo(dl, ImVec2(lp.x + w * 0.5f, lp.y + 22), 17.f);
    nav_label(lp, ImVec2(lp.x + w, lp.y + 44), (std::string("Photon Pulse Launcher ") + hl::kLauncherVersion).c_str(),
              fx::tween(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.f : 0.f));
    ImGui::Dummy(ImVec2(0, 14));

    // Seçili gösterge (cam zemin + sol vurgu çubuğu) yeni bölüme kayarak gider.
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4));
    float selY = 0, selH = 0, x0 = 0, x1 = 0;
    for (int i = 0; i < kSectionCount; ++i) {
        ImVec2 mn, mx;
        if (nav_item(i, s.section == i, mn, mx)) go(s, i);
        if (s.section == i) selY = mn.y, selH = mx.y - mn.y;
        x0 = mn.x, x1 = mx.x;
    }
    ImGui::PopStyleVar();
    dl->ChannelsSetCurrent(0);
    const float y = fx::tween("##navy", selY, 15.f);
    fx::glass(dl, ImVec2(x0, y), ImVec2(x1, y + selH), 10.f, 0.35f, with_alpha(kCard, 0.95f));
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(ImVec2(x0 - 10, y + 12), ImVec2(x0 - 7, y + selH - 12), IM_COL32_WHITE, 2.f);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, ImVec2(x0, y), ImVec2(x0, y + selH),
                                                  ImGui::GetColorU32(kAccent), ImGui::GetColorU32(kAccent2));
    dl->ChannelsMerge();

    account_box(a, s);
    ImGui::EndChild();
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(mx.x - 1, mn.y), ImVec2(mx.x - 1, mx.y), ImGui::GetColorU32(kBorder));
}

} // namespace

int         shell_section_count() { return kSectionCount; }
const char* shell_section_key(int i) { return i >= 0 && i < kSectionCount ? kSections[i].name : ""; }

void shell_select_shot(Shell& s, int shotTab) {
    static const int kSec[] = {0, 3, kSettings, 5, 1, kSettings, 4, 2, 6, kMusic, kMusic - 1};
    static const int kSub[] = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0};
    const int t = shotTab < 0 ? 0 : shotTab > 10 ? 10 : shotTab;
    s.section = kSec[t], s.sub = kSub[t];
}

void shell_open_music() {
    if (g_shell) go(*g_shell, kMusic);
}

void shell_pulse() {
    if (g_shell) g_shell->from = g_shell->section, g_shell->at = ImGui::GetTime();
}

void shell_draw(App& a, Shell& s, bool instant) {
    g_shell = &s;
    a.guard.visible = false;  // page_guard bu karede çizilirse yeniden true olur (sürükle-bırak hedefi)
    theme_tick();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    fx::backdrop(ImGui::GetBackgroundDrawList(), vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y));
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##ana", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse |
                                     ImGuiWindowFlags_NoBackground);
    sidebar(a, s);
    ImGui::SameLine(0, 0);

    // 150 ms ease-out solma + 8 px yönlü kayma. Alt sekme ve kategori değişiminde içerik 8 px aşağıdan yükselir.
    const float ease = instant ? 1.f : fx::progress(s.at, fx::kFade);
    const float dir = s.section > s.from ? 1.f : s.section < s.from ? -1.f : 0.f;
    const float slide = reduce_motion() ? 0.f : 8.f * (1.f - ease);
    const float dx = slide * dir, dy = dir == 0 ? slide : 0.f;
    ImGui::BeginGroup();
    if (kSections[s.section].catbar) {  // üst bölge: yatay kategori çubuğu (+ ekle / düzenle hapları)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(32, 14));
        ImGui::BeginChild("##ustcubuk", ImVec2(0, 66), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        category_bar(a);
        ImGui::EndChild();
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(mn.x, mx.y - 1), ImVec2(mx.x, mx.y - 1), ImGui::GetColorU32(kBorder));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.0f + ease);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(32, 24));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + dx);
    ImGui::BeginChild("##icerik", ImVec2(ImGui::GetContentRegionAvail().x - dx, -kBarH), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy);
    kSections[s.section].page(a);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    music_bar(a);  // v7.3: her sayfanın altında sabit mini oynatıcı
    ImGui::EndGroup();
    welcome_draw(a);  // ilk açılış karşılama sihirbazı (tam pencere)
    unlock_popup(a);  // OYNA: kilitli hesap şifresi (hangi sayfada olursa olsun)
    vt_popup(a);      // OYNA: Modrinth'te doğrulanmamış mod sorusu
    crash_popup(a);   // v3.3: oyun çöktüyse çökme doktoru
    hunt_popups(a);   // v7.7: Mod Avcısı soru/sonuç pencereleri
    handoff_popup(a); // v7.7: Dünya Devri (QR + aktarım)
    ImGui::End();
}

} // namespace hl

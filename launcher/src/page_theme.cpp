// page_theme.cpp — v5.1 görsel kimlik ayarları: iki imza tema için canlı önizleme kartları, vurgu rengi örnekleri,
// "Hareketi azalt" ve karşılama sihirbazını yeniden açma (Ayarlar > Genel). Ana Ekran'da v5.1 öncesi kullanıcıya bir kez
// gösterilen "yeni görünüm" şeridi de burada. Seçimler hemen uygulanır (150 ms renk geçişi) ve launcher.json'a yazılır.
#include "app.h"
#include "ui_fx.h"
#include "ui_icons.h"

namespace hl {
using namespace hl::ui;

const char* theme_name(int i) {  // T("...") düz metin olmalı (tools/gen_i18n.cmake)
    return i == 1 ? T("Sakin Gece") : T("Karbon");
}

const char* accent_name(int i) {
    switch (i) {
    case 0: return T("Aurora");
    case 1: return T("Adaçayı");
    case 2: return T("Photon Mavi");
    case 3: return T("Zümrüt");
    case 4: return T("Yakut");
    default: return T("Mor");
    }
}

void theme_choose(App& a, int theme) {
    a.cfg.theme = kThemes[theme].key;
    theme_apply(a.cfg.theme.c_str(), a.cfg.accent.c_str(), true);
    a.add(config_save(a.cfg) ? Ts("Tema: ") + theme_name(theme) : std::string("launcher.json yazılamadı"));
}

void accent_choose(App& a, int i) {
    a.cfg.accent = kAccents[i].key;
    set_accent(kAccents[i].key);
    a.add(config_save(a.cfg) ? Ts("Vurgu rengi: ") + accent_name(i) : std::string("launcher.json yazılamadı"));
}

// Temanın küçük canlı önizlemesi: kendi paletiyle zemin lekesi, yan menü, iki kart, vurgu butonu ve metin çizgileri.
// Ekrandaki temadan bağımsız çizilir, böylece iki tema yan yana karşılaştırılabilir.
bool theme_preview(const char* id, int theme, int accent, bool selected, ImVec2 size) {
    const Palette p = make_palette(theme, accent);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImGuiID gid = ImGui::GetItemID();
    const float h = fx::tween(gid, hov ? 1.f : 0.f, 18.f), s = fx::tween(gid + 1, selected ? 1.f : 0.f);
    const float lift = 3.f * h;
    const ImVec2 a(p0.x, p0.y - lift), b(p0.x + size.x, p0.y + size.y - lift);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto c = [](const ImVec4& v, float k = 1.f) { return ImGui::GetColorU32(ImVec4(v.x, v.y, v.z, v.w * k)); };
    const float rr = 18.f, labelH = 46.f;
    fx::shadow(dl, a, b, rr, 0.3f + 0.7f * h);
    dl->AddRectFilled(a, b, c(p.bg), rr);
    // Önizleme alanı (etiket şeridinin üstü)
    const ImVec2 q0(a.x + 12, a.y + 12), q1(b.x - 12, b.y - labelH);
    dl->PushClipRect(q0, q1, true);
    dl->AddRectFilled(q0, q1, c(p.bg), 12.f);
    dl->AddCircleFilled(ImVec2(q1.x - 20, q0.y + 6), (q1.y - q0.y) * 0.7f, c(p.accent, p.light ? 0.22f : 0.16f), 48);
    dl->AddCircleFilled(ImVec2(q0.x + 10, q1.y + 10), (q1.y - q0.y) * 0.55f, c(p.second, p.light ? 0.15f : 0.10f), 48);
    const float sw = (q1.x - q0.x) * 0.22f;
    dl->AddRectFilled(q0, ImVec2(q0.x + sw, q1.y), c(p.side), 12.f, ImDrawFlags_RoundCornersLeft);
    for (int i = 0; i < 4; ++i) {
        const float y = q0.y + 18 + static_cast<float>(i) * 16;
        dl->AddRectFilled(ImVec2(q0.x + 10, y), ImVec2(q0.x + sw - 12, y + 6), c(i == 0 ? p.accentInk : p.muted, i == 0 ? 1.f : 0.6f), 3.f);
    }
    const float cx = q0.x + sw + 12, cw = q1.x - cx - 12;
    dl->AddRectFilled(ImVec2(cx, q0.y + 14), ImVec2(cx + cw * 0.55f, q0.y + 24), c(p.text), 4.f);
    dl->AddRectFilled(ImVec2(cx, q0.y + 30), ImVec2(cx + cw * 0.8f, q0.y + 36), c(p.muted, 0.8f), 3.f);
    const ImVec2 k0(cx, q0.y + 48), k1(cx + cw, q1.y - 12);
    dl->AddRectFilled(k0, k1, c(p.card, 1.f), 12.f);
    dl->AddRect(k0, k1, c(p.border), 12.f);
    dl->AddRectFilled(ImVec2(k0.x + 12, k0.y + 14), ImVec2(k0.x + 12 + cw * 0.4f, k0.y + 22), c(p.text, 0.85f), 4.f);
    dl->AddRectFilled(ImVec2(k0.x + 12, k0.y + 30), ImVec2(k0.x + 12 + cw * 0.6f, k0.y + 35), c(p.muted, 0.7f), 3.f);
    dl->AddRectFilled(ImVec2(k1.x - 80, k1.y - 32), ImVec2(k1.x - 12, k1.y - 12), c(p.accent), 10.f);
    dl->AddRectFilled(ImVec2(k1.x - 64, k1.y - 24), ImVec2(k1.x - 28, k1.y - 20), c(p.onAccent), 2.f);
    dl->PopClipRect();
    // Etiket: tema ikonu + ad (ekrandaki temanın renkleriyle değil, önizlenen temanın kendi metin rengiyle)
    const float ly = b.y - labelH * 0.5f - 2;
    draw_icon(dl, theme == 1 ? Icon::Moon : Icon::Chip, ImVec2(a.x + 30, ly), 20.f, c(p.accentInk));
    ImGui::PushFont(g_font.semi);
    dl->AddText(ImVec2(a.x + 50, ly - ImGui::GetTextLineHeight() * 0.5f), c(p.text), theme_name(theme));
    ImGui::PopFont();
    // Çerçeve: seçiliyse vurgu halkası + onay
    dl->AddRect(a, b, c(mix(p.border, p.accentInk, s)), rr, ImDrawFlags_None, 1.f + 1.5f * s);
    if (s > 0.01f) {
        const ImVec2 cc(b.x - 26, ly);
        dl->AddCircleFilled(cc, 11.f, c(with_alpha(p.accent, s)));
        draw_icon(dl, Icon::Check, cc, 14.f, c(with_alpha(p.onAccent, s)), 2.4f);
    }
    fx::focus_ring(dl, a, b, rr);
    return pressed;
}

void accent_swatches(App& a) {
    const int cur = accent_index(a.cfg.accent.c_str());
    const float y = ImGui::GetCursorPosY();
    for (int i = 0; i < kAccentCount; ++i) {
        if (i) ImGui::SameLine(0, 6);
        ImGui::SetCursorPosY(y);
        ImGui::PushID(i);
        if (fx::swatch("##renk", kAccents[i].color, i == cur, 28.f) && i != cur) accent_choose(a, i);
        ImGui::PopID();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", accent_name(i));
    }
    ImGui::SameLine(0, 14);
    ImGui::SetCursorPosY(y + 12);
    ImGui::TextDisabled("%s", accent_name(cur));
}

void theme_card(App& a) {
    card_begin("##tema", T("Görünüm ve tema"),
               T("İki imza tema. Seçim hemen uygulanır ve launcher.json'a kaydedilir. Oyun açıkken launcher çizim yapmaz."));
    const int cur = theme_current(), acc = accent_index(a.cfg.accent.c_str());
    const float gap = 16.f, w = std::min(300.f, (ImGui::GetContentRegionAvail().x - gap) * 0.5f);
    for (int t = 0; t < kThemeCount; ++t) {
        if (t) ImGui::SameLine(0, gap);
        ImGui::PushID(t);
        if (theme_preview("##onizleme", t, acc, t == cur, ImVec2(w, w * 0.62f)) && t != cur) theme_choose(a, t);
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, 4));
    row(T("Vurgu rengi"));
    accent_swatches(a);
    row(T("Hareket"));
    bool reduce = a.cfg.reduceMotion;
    if (ImGui::Checkbox(T("Animasyonları azalt"), &reduce)) {
        a.cfg.reduceMotion = reduce;
        set_reduce_motion(reduce);
        if (!config_save(a.cfg)) a.add("launcher.json yazılamadı");
    }
    hint(T("Tikliyken sayfa kayması ve tema renk geçişi kapanır, yalnızca kısa solma kalır."));
    row(T("Oyun açılınca"));
    bool mini = a.cfg.minimizeOnPlay;
    if (ImGui::Checkbox(T("Launcher'ı simge durumuna küçült"), &mini)) {
        a.cfg.minimizeOnPlay = mini;
        if (!config_save(a.cfg)) a.add("launcher.json yazılamadı");
    }
    hint(T("Oyun açıkken launcher hiç çizim yapmaz ve animasyonları durur, böylece oyun içi FPS etkilenmez. Oyun kapanınca pencere geri gelir."));
    row(T("Discord"));  // v7.4
    bool dc = a.cfg.discordRpc;
    ImGui::BeginDisabled(a.discord_id().empty());
    if (ImGui::Checkbox(T("Discord'da oynadığım sürümü göster"), &dc)) {
        a.cfg.discordRpc = dc;
        if (dc) a.discord.start(a.discord_id()), a.discord_idle();
        else a.discord.stop();
        if (!config_save(a.cfg)) a.add("launcher.json yazılamadı");
    }
    ImGui::EndDisabled();
    hint(a.discord_id().empty() ? T("Bu derlemede Discord uygulama kimliği yok (resmi PPL derlemelerinde var).")
                                : a.discord.connected() ? T("Discord'a bağlı. Profilinde Minecraft sürümü, kategori ve süre görünür.")
                                                        : T("Discord açık değil. Açınca 30 saniye içinde kendiliğinden bağlanır."));
    row(T("Karşılama"));
    if (fx::button(T("Karşılama sihirbazını aç"), ImVec2(0, 0), false, Icon::Sparkle)) welcome_open(0);
    card_end();
}

void theme_hint(App& a) {
    if (a.cfg.themeHintSeen) return;
    card_begin("##yenigorunum", nullptr);
    icon_inline(Icon::Sparkle, ImGui::GetColorU32(kAccentInk), 22.f);
    ImGui::SameLine(0, 12);
    ImGui::BeginGroup();
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(T("Yeni görünüm: Pro Client (Karbon)"));
    ImGui::PopFont();
    muted_wrapped(T("Ayarların ve kategorilerin aynen korundu. Açık krem tema kaldırıldı. Sakin Gece temasına ve diğer vurgu renklerine Ayarlar > Genel bölümünden geçebilirsin."));
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 2));
    if (fx::button(T("Temamı seç"), ImVec2(0, 0), true, Icon::Sparkle)) {
        a.cfg.themeHintSeen = true;
        config_save(a.cfg);
        welcome_open(0);
    }
    ImGui::SameLine();
    if (fx::button(T("Şimdilik kapat"), ImVec2(0, 0), false, Icon::Close)) {
        a.cfg.themeHintSeen = true;
        if (!config_save(a.cfg)) a.add("launcher.json yazılamadı");
    }
    card_end();
}

} // namespace hl

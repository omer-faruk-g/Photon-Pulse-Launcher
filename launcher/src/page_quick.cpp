// page_quick.cpp — v4.0 Ana Ekran: Hızlı Sunucu Girişi (favori sunucular, tek tıkla doğrudan bağlanma) ve
// kategori başına tek tuşlu sunucu komutları. Komutlar OYNA'da hybridengine.properties'e yazılır (page_hud.cpp).
#include "app.h"
#include "quickplay.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;

namespace {

struct QuickUi {
    char name[32] = {0}, addr[256] = {0};
    int  cat = 0;  // 0 = etkin kategori, i+1 = categories[i]
    std::string err;
};
QuickUi g_q;

std::string category_name(const App& a, const std::string& id) {
    for (const auto& k : a.cfg.categories)
        if (k.id == id) return k.name;
    return "";
}

// Direct Launch: sunucunun kategorisine geçer, adresi bir sonraki başlatmaya verir ve OYNA'yı başlatır.
void direct_launch(App& a, const FavServer& s) {
    if (!s.category.empty() && category_find(a.cfg, s.category)) category_switch(a, s.category);
    a.joinAddr = s.addr;
    a.add("Hızlı giriş: " + s.name + " (" + s.addr + ")");
    a.play();
}

} // namespace

void quick_servers_card(App& a) {
    card_begin("##hizligiris", T("Hızlı Sunucu Girişi"),
               T("Favori sunucuya tek tıkla bağlan: oyun ana menüyü atlayıp doğrudan sunucuya girer. Sunucuya kategori atarsan önce o kategoriye geçilir."));
    const bool busy = a.job.busy() || a.watch.running() > 0;
    int removeAt = -1;
    for (std::size_t i = 0; i < a.cfg.servers.size(); ++i) {
        const FavServer s = a.cfg.servers[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginDisabled(busy);
        if (fx::button(T("Bağlan"), ImVec2(110, 0), true, Icon::Play)) direct_launch(a, s);
        ImGui::EndDisabled();
        ImGui::SameLine(0, 14);
        ImGui::BeginGroup();
        ImGui::TextUnformatted(s.name.c_str());
        const std::string cn = category_name(a, s.category);
        ImGui::TextDisabled("%s%s%s", s.addr.c_str(), cn.empty() ? "" : "  ·  ", cn.c_str());
        ImGui::EndGroup();
        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 40);
        if (fx::button("##sil", ImVec2(34, 30), false, Icon::Close)) removeAt = static_cast<int>(i);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Favorilerden kaldır"));
        ImGui::PopID();
    }
    if (removeAt >= 0) {
        a.add("Favori sunucu kaldırıldı: " + a.cfg.servers[static_cast<std::size_t>(removeAt)].name);
        a.cfg.servers.erase(a.cfg.servers.begin() + removeAt);
        config_save(a.cfg);
    }
    if (a.cfg.servers.empty()) ImGui::TextDisabled("%s", T("Henüz favori sunucu yok."));

    ImGui::Dummy(ImVec2(0, 4));
    ImGui::SetNextItemWidth(170);
    ImGui::InputTextWithHint("##sunad", T("Ad"), g_q.name, sizeof(g_q.name));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(250);
    ImGui::InputTextWithHint("##sunadres", T("Adres (ör. play.ornek.net)"), g_q.addr, sizeof(g_q.addr));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    const std::string curCat = g_q.cat > 0 && g_q.cat <= static_cast<int>(a.cfg.categories.size())
                                   ? a.cfg.categories[static_cast<std::size_t>(g_q.cat - 1)].name
                                   : std::string(T("Herhangi"));
    if (ImGui::BeginCombo("##sunkat", curCat.c_str())) {
        if (ImGui::Selectable(T("Herhangi"), g_q.cat == 0)) g_q.cat = 0;
        for (std::size_t i = 0; i < a.cfg.categories.size(); ++i)
            if (ImGui::Selectable(a.cfg.categories[i].name.c_str(), g_q.cat == static_cast<int>(i) + 1)) g_q.cat = static_cast<int>(i) + 1;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(static_cast<int>(a.cfg.servers.size()) >= kMaxServers);
    if (fx::button(T("Ekle##sun"), ImVec2(90, 0), false, Icon::Plus)) {
        const std::string addr = normalize_server_addr(g_q.addr);
        std::string name = g_q.name[0] ? g_q.name : addr;
        if (addr.empty()) g_q.err = T("Geçersiz adres: host veya host:port (1-65535)");
        else if (!valid_category_name(name)) g_q.err = T("Ad 1-24 karakter olmalı");
        else {
            FavServer s{name, addr, g_q.cat > 0 ? a.cfg.categories[static_cast<std::size_t>(g_q.cat - 1)].id : ""};
            a.cfg.servers.push_back(s);
            config_save(a.cfg);
            a.add("Favori sunucu eklendi: " + name + " (" + addr + ")");
            g_q = QuickUi{};
        }
    }
    ImGui::EndDisabled();
    if (!g_q.err.empty()) ImGui::TextColored(kWarn, "%s", g_q.err.c_str());
    card_end();
}

void quick_cmds_card(App& a) {
    card_begin("##kisakomut", T("Kısa Komut Tuşları"),
               T("Oyunda tek tuşla sunucu komutu gönderir (bu kategori). Tuş atanmamış satır çalışmaz. Hiç komut yoksa oyuna hiçbir şey yüklenmez."));
    const bool home = active_target(a.cfg).home || !a.cfg.catLegacy;
    ImGui::BeginDisabled(!home);
    bool changed = false;
    if (a.cfg.quick.empty()) {
        if (fx::button(T("Önerileri ekle (/hub, /spawn, /lobby)"), ImVec2(0, 0), false, Icon::Plus)) a.cfg.quick = quick_defaults(), changed = true;
    }
    int removeAt = -1;
    for (std::size_t i = 0; i < a.cfg.quick.size(); ++i) {
        QuickCmd& q = a.cfg.quick[i];
        ImGui::PushID(static_cast<int>(i));
        char key[24], cmd[128];
        std::snprintf(key, sizeof(key), "%s", q.key.c_str());
        std::snprintf(cmd, sizeof(cmd), "%s", q.cmd.c_str());
        ImGui::SetNextItemWidth(120);
        ImGui::InputTextWithHint("##tus", T("Tuş"), key, sizeof(key), ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (!key[0] || valid_zoom_key(key)) q.key = key, changed = true;
            else a.add(std::string("Geçersiz tuş: ") + key + " (A-Z, 0-9, F1-F12, MOUSE4 ...)");
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(260);
        ImGui::InputTextWithHint("##komut", "/hub", cmd, sizeof(cmd));
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (valid_quick_cmd(cmd)) q.cmd = cmd, changed = true;
            else a.add(std::string("Geçersiz komut: ") + cmd + " (/ ile başlamalı)");
        }
        ImGui::SameLine();
        if (fx::button("##komutsil", ImVec2(34, 30), false, Icon::Close)) removeAt = static_cast<int>(i);
        if (q.key.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", T("tuş yok, çalışmaz"));
        }
        ImGui::PopID();
    }
    if (removeAt >= 0) a.cfg.quick.erase(a.cfg.quick.begin() + removeAt), changed = true;
    if (!a.cfg.quick.empty() && static_cast<int>(a.cfg.quick.size()) < kMaxQuick &&
        fx::button(T("Komut ekle"), ImVec2(0, 0), false, Icon::Plus))
        a.cfg.quick.push_back({"", "/"}), changed = true;
    ImGui::EndDisabled();
    hint(T("Sohbet veya menü açıkken tuşlar çalışmaz. Aynı komut saniyede en fazla bir kez gönderilir."));
    if (!home) hint(T("Bu kategoride kısa komutlar yalnızca 1.21.7 (HybridEngine) sürümünde çalışır."));
    if (changed) config_save(a.cfg);
    card_end();
}

} // namespace hl

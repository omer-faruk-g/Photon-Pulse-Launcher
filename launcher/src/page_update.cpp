// page_update.cpp — v6.5 Ayarlar > Genel > Güncellemeler kartı ve Oyna sayfasındaki "güncelleme hazır" şeridi.
#include "app.h"
#include "ui_fx.h"
#include "ui_icons.h"

#include <GLFW/glfw3.h>

namespace hl {
using namespace hl::ui;
namespace {

void restart_now(App& a) {
    std::string err;
    if (a.watch.running() > 0) {
        a.add("Oyun açıkken launcher yeniden başlatılmaz. Oyunu kapatınca dene.");
        return;
    }
    if (!upd_restart(err)) {
        a.add("Yeniden başlatılamadı: " + err);
        return;
    }
    if (GLFWwindow* w = glfwGetCurrentContext()) glfwSetWindowShouldClose(w, GLFW_TRUE);
}

} // namespace

void update_card(App& a) {
    card_begin("##guncelleme", T("Güncellemeler"),
               T("Yeni sürüm çıkınca launcher onu PPL derleme sunucusundan indirir, GitHub'daki SHA-256 parmak izleriyle doğrular ve bir sonraki açılışta kendini günceller. Oyun açıkken indirme yapılmaz."));
    bool on = a.cfg.autoUpdate;
    row(T("Otomatik güncelle"));
    if (ImGui::Checkbox("##otoguncel", &on)) {
        a.cfg.autoUpdate = on;
        a.upd.set_auto(on);
        a.add(config_save(a.cfg) ? std::string("Otomatik güncelleme: ") + (on ? "açık" : "kapalı")
                                 : std::string("launcher.json yazılamadı"));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", on ? T("Açık") : T("Kapalı"));

    const UpdStatus st = a.upd.status();
    row(T("Kurulu sürüm"));
    ImGui::TextUnformatted(kLauncherVersion);
    row(T("Durum"));
    std::string msg = st.msg.empty() ? Ts("Henüz denetlenmedi.") : Ts(st.msg);
    if (st.percent >= 0 && st.state == UpdState::Building) msg += " %" + std::to_string(st.percent);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(msg.c_str());
    ImGui::PopTextWrapPos();
    row("");
    const bool busy = st.state == UpdState::Checking || st.state == UpdState::Building || st.state == UpdState::Downloading;
    ImGui::BeginDisabled(busy);
    if (fx::button(T("Şimdi denetle"), ImVec2(0, 0), false, Icon::Refresh)) a.upd.check_now();
    ImGui::EndDisabled();
    if (st.state == UpdState::Available) {  // v7.0 macOS: yalnızca bildirim
        ImGui::SameLine();
        if (fx::button(T("İndirme sayfasını aç"), ImVec2(0, 0), true, Icon::Download) && !open_url(kUpdDownloadPage))
            a.add("Tarayıcı açılamadı: " + std::string(kUpdDownloadPage));
    }
    if (st.state == UpdState::Ready) {
        ImGui::SameLine();
        ImGui::BeginDisabled(a.watch.running() > 0);
        if (fx::button(T("Yeniden başlat ve güncelle"), ImVec2(0, 0), true, Icon::Download)) restart_now(a);
        ImGui::EndDisabled();
    }
    muted_wrapped((Ts("Güncelleme günlüğü: ") + U(data_file("update.log"))).c_str());
    card_end();
}

void update_hint(App& a) {
    std::string ver;
    if (!a.upd.staged(ver)) return;
    card_begin("##guncellemehazir", nullptr);
    icon_inline(Icon::Download, ImGui::GetColorU32(kAccentInk), 22.f);
    ImGui::SameLine(0, 12);
    ImGui::BeginGroup();
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted((Ts("Güncelleme hazır: v") + ver).c_str());
    ImGui::PopFont();
    muted_wrapped(T("İndirildi ve doğrulandı. Launcher bir sonraki açılışta kendini günceller. İstersen şimdi yeniden başlat."));
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0, 2));
    ImGui::BeginDisabled(a.watch.running() > 0);
    if (fx::button(T("Yeniden başlat ve güncelle"), ImVec2(0, 0), true, Icon::Download)) restart_now(a);
    ImGui::EndDisabled();
    card_end();
}

} // namespace hl

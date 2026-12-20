// page_hunt.cpp — v7.7 Mod Avcısı arayüzü (mantık modhunt.cpp'de). Av sürerken çökme doktoru penceresi açılmaz:
// oyun çökünce avın sonraki turu kendiliğinden planlanır ve oyun yeniden açılır. Oyun çökmeden kapanırsa tek soru
// sorulur ("Sorun yine oldu mu?"), çünkü bazı sorunlar çökme değil (görüntü bozulması, donma) ya da kullanıcı oyunu
// sorun çıkmadan kapatmış olabilir.
#include <cctype>
#include <fstream>
#include <sstream>

#include "app.h"

namespace hl {
using namespace hl::ui;

namespace {

fs::path state_file() { return data_file("modhunt.json"); }

bool is_jar(const fs::path& p) {
    std::string e = U(p.extension());
    for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ".jar";
}

void save(const App& a) {
    std::ofstream f(state_file(), std::ios::binary | std::ios::trunc);
    f << hunt_to_json(a.hunt);
}

std::string fmt1(const char* tmpl, const std::string& x) {
    char buf[1024];
    std::snprintf(buf, sizeof(buf), tmpl, x.c_str());
    return buf;
}

std::string fmt_round(const ModHunt& h) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), T("Tur %d / en çok %d. Şüpheli mod: %d, bu turda açık: %d."), h.round + 1,
                  hunt_max_rounds(h.mods.size()), static_cast<int>(h.suspects.size()), static_cast<int>(h.testing.size()));
    return buf;
}

std::string join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : ", ") + x;
    return s;
}

void next_round(App& a, bool crashed) {
    hunt_result(a.hunt, crashed);
    std::string err;
    if (!hunt_apply(a.hunt, err)) a.add("Mod Avcısı: dosya taşınamadı: " + err);
    a.modsScanned = false;
    save(a);
    if (a.hunt.done) {
        a.huntResultOpen = true;
        return;
    }
    a.add("Mod Avcısı: " + fmt_round(a.hunt) + " Oyun yeniden açılıyor, sorunu tekrar dene.");
    a.huntPlayPending = true;
}

} // namespace

bool hunt_possible(App& a) {
    int n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(a.user_dir(), ec))
        if (e.is_regular_file(ec) && is_jar(e.path()) && ++n >= 2) return true;
    return false;
}

void hunt_load(App& a) {
    std::ifstream f(state_file(), std::ios::binary);
    if (!f) return;
    std::stringstream ss;
    ss << f.rdbuf();
    ModHunt h;
    if (!hunt_from_json(ss.str(), h) || !h.active) return;
    a.hunt = h;
    if (h.done) {
        a.huntResultOpen = true;  // sonuç gösterilmeden kapanmış: göster, kapatınca her şey geri konur
    } else {
        std::string err;
        if (!hunt_apply(a.hunt, err)) a.add("Mod Avcısı: dosya taşınamadı: " + err);
        a.add("Mod Avcısı yarım kaldı: " + fmt_round(h) + " OYNA'ya basıp devam et ya da Modlar sayfasından durdur.");
    }
}

void hunt_start(App& a) {
    if (a.hunt.active) return;
    if (a.watch.running() > 0) return a.add("Mod Avcısı: önce oyunu kapat.");
    std::vector<HuntMod> mods;
    for (const ModInfo& m : scan_mods(a.user_dir())) {
        HuntMod h{m.file, m.provides, {}};
        if (!m.id.empty() && std::find(h.provides.begin(), h.provides.end(), m.id) == h.provides.end()) h.provides.push_back(m.id);
        for (const ModDep& d : m.deps) h.needs.push_back(d.id);
        mods.push_back(std::move(h));
    }
    if (mods.size() < 2) return a.add("Mod Avcısı: mod klasöründe en az 2 mod olmalı.");
    a.hunt = hunt_begin(U(a.user_dir()), std::move(mods));
    std::string err;
    if (!hunt_apply(a.hunt, err)) {
        a.add("Mod Avcısı başlatılamadı: " + err);
        hunt_restore_all(a.user_dir(), err);
        a.hunt = ModHunt{};
        return;
    }
    a.modsScanned = false;
    save(a);
    a.add("Mod Avcısı başladı (" + std::to_string(a.hunt.mods.size()) + " mod). İlk tur: modların hepsi kapalı. "
          "Oyun açılıyor, sorunu tekrar dene.");
    a.huntPlayPending = true;
}

void hunt_on_exit(App& a, bool crashed) {
    if (!a.hunt.active || a.hunt.done) return;
    if (crashed) {
        a.add("Mod Avcısı: oyun bu turda çöktü.");
        return next_round(a, true);
    }
    a.huntAsk = true;
}

void hunt_stop(App& a, const std::string& disableJar) {
    std::string err;
    const fs::path dir = a.hunt.userDir.empty() ? a.user_dir() : P(a.hunt.userDir);
    if (!hunt_restore_all(dir, err)) a.add("Mod Avcısı: bazı modlar geri konamadı: " + err);
    if (!disableJar.empty()) {
        if (crash_disable_jar(dir, disableJar, err))
            a.add("Devre dışı bırakıldı (.disabled_by_ppl): " + disableJar + ". Modlar sayfasından geri alınabilir.");
        else
            a.add("Mod taşınamadı: " + err);
    }
    a.hunt = ModHunt{};
    a.huntAsk = a.huntResultOpen = a.huntPlayPending = false;
    a.modsScanned = false;
    std::error_code ec;
    fs::remove(state_file(), ec);
}

void hunt_popups(App& a) {
    if (a.huntPlayPending && !a.job.busy() && a.watch.running() == 0) {
        a.huntPlayPending = false;
        a.play();
    }
    // Oyun çökmeden kapandı: tek soru.
    const char* ask = T("Mod Avcısı##huntask");
    if (a.huntAsk && !ImGui::IsPopupOpen(ask)) ImGui::OpenPopup(ask);
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    if (ImGui::BeginPopupModal(ask, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(g_font.semi);
        ImGui::TextWrapped("%s", T("Oyun çökmeden kapandı. Sorun bu turda yine oldu mu?"));
        ImGui::PopFont();
        muted_wrapped(fmt_round(a.hunt).c_str());
        ImGui::Dummy(ImVec2(0, 6));
        int pick = 0;
        if (accent_button(T("Hayır, sorun olmadı"), ImVec2(0, 0))) pick = 1;
        ImGui::SameLine();
        if (ImGui::Button(T("Evet, sorun yine oldu"))) pick = 2;
        ImGui::SameLine();
        if (ImGui::Button(T("Avı durdur"))) pick = 3;
        if (pick) {
            a.huntAsk = false;
            ImGui::CloseCurrentPopup();
            if (pick == 3) hunt_stop(a), a.add("Mod Avcısı durduruldu, tüm modlar geri konuldu.");
            else next_round(a, pick == 2);
        }
        ImGui::EndPopup();
    }
    // Sonuç.
    const char* res = T("Mod Avcısı: sonuç##huntres");
    if (a.huntResultOpen && !ImGui::IsPopupOpen(res)) ImGui::OpenPopup(res);
    ImGui::SetNextWindowSize(ImVec2(600, 0));
    if (ImGui::BeginPopupModal(res, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) {
        const ModHunt& h = a.hunt;
        ImGui::PushFont(g_font.semi);
        if (h.outcome == "found") {
            ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
            ImGui::TextWrapped("%s", fmt1(T("Suçlu bulundu: %s"), h.culprit).c_str());
            ImGui::PopStyleColor();
        } else if (h.outcome == "not_mods") {
            ImGui::TextWrapped("%s", T("Sorun senin eklediğin modlarda değil: hiç mod yokken de oldu."));
        } else if (h.outcome == "tangled") {
            ImGui::TextWrapped("%s", T("Kalan modlar birbirine bağlı, ayrı ayrı denenemiyor."));
        } else {
            ImGui::TextWrapped("%s", T("Sorun her turda aynı şekilde tekrarlanmadı, kesin suçlu bulunamadı."));
        }
        ImGui::PopFont();
        if (h.outcome == "found")
            muted_wrapped(fmt1(T("%s turda bulundu. Bu modu kapatırsan diğer modların hepsi yerine geri konur."),
                               std::to_string(h.round)).c_str());
        else if (h.outcome == "not_mods")
            muted_wrapped(T("Kategori modpack'i, Java, bellek ayarı ya da ekran kartı sürücüsü kaynaklı olabilir. Modların hepsi geri konur."));
        else if (h.outcome == "tangled")
            muted_wrapped(fmt1(T("Şüpheliler: %s"), join(h.suspects)).c_str());
        else
            muted_wrapped(T("Sorun bazen oluyor olabilir. Modların hepsi geri konur, istersen avı yeniden başlat."));
        ImGui::Dummy(ImVec2(0, 6));
        bool close = false;
        std::string disable;
        if (h.outcome == "found" && accent_button(T("Bu modu kapat, diğerlerini geri koy"), ImVec2(0, 0))) close = true, disable = h.culprit;
        if (h.outcome == "found") ImGui::SameLine();
        if (ImGui::Button(T("Hepsini geri koy"))) close = true;
        if (close) {
            ImGui::CloseCurrentPopup();
            hunt_stop(a, disable);
        }
        ImGui::EndPopup();
    }
}

void hunt_card(App& a, bool offerStart) {
    if (!a.hunt.active) {
        if (!offerStart || !hunt_possible(a)) return;
        ImGui::Dummy(ImVec2(0, 8));
        card_begin("##modhunt", T("Mod Avcısı"),
                   T("Oyun çöküyor ya da bozuk görünüyor ama hangi mod olduğunu bilmiyor musun? Mod Avcısı modlarını yarı yarıya kapatıp oyunu kendisi yeniden açar. Her turda sorunu tekrar dene, birkaç turda suçlu bulunur. Av bitince her mod yerine geri konur."));
        ImGui::BeginDisabled(a.job.busy() || a.watch.running() > 0);
        if (accent_button(T("Avı başlat"), ImVec2(0, 0))) hunt_start(a);
        ImGui::EndDisabled();
        card_end();
        return;
    }
    if (a.hunt.done) return;
    ImGui::Dummy(ImVec2(0, 8));
    card_begin("##modhunt", T("Mod Avcısı çalışıyor"), fmt_round(a.hunt).c_str());
    muted_wrapped(T("OYNA'ya bas ve sorunu tekrar dene. Oyun çökerse sonraki tur kendiliğinden başlar. Kapatılan modlar .ppl_mod_hunt klasöründe bekler."));
    ImGui::BeginDisabled(a.watch.running() > 0);
    if (ImGui::Button(T("Avı durdur (tüm modları geri koy)"))) {
        hunt_stop(a);
        a.add("Mod Avcısı durduruldu, tüm modlar geri konuldu.");
    }
    ImGui::EndDisabled();
    card_end();
}

} // namespace hl

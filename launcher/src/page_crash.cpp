// page_crash.cpp — v3.3 Akıllı Çökme Doktoru: oyun bekçisi, analiz ve sade özet penceresi (mantık crashdoc.cpp'de).
#include "app.h"

namespace hl {
using namespace hl::ui;
namespace {

std::string fmt(const char* tmpl, const std::string& a, const std::string& b = "", const std::string& c = "") {
    char buf[1024];
    std::snprintf(buf, sizeof(buf), tmpl, a.c_str(), b.c_str(), c.c_str());
    return buf;
}

bool installable(const std::string& id) {
    return !id.empty() && id != "minecraft" && id != "java" && id != "fabricloader" && id != "fabric-loader" &&
           id != "quilt_loader";
}

// Seçili dilde sade özet (şablonlar T() tablosunda).
std::string summary(const CrashDiag& d) {
    switch (d.kind) {
    case CrashKind::MissingDep: return fmt(T("%s modu %s modunu istiyor ama kurulu değil."), d.modId, d.depId);
    case CrashKind::WrongDep:
        return fmt(T("%s modu %s modunun başka bir sürümünü istiyor (kurulu: %s)."), d.modId, d.depId, d.detail);
    case CrashKind::Incompatible: return fmt(T("%s modu %s ile uyumsuz. İkisinden birini devre dışı bırak."), d.modId, d.depId);
    case CrashKind::WrongMc: return fmt(T("%s modu bu Minecraft sürümünde çalışmıyor (oyundaki sürüm: %s)."), d.modId, d.detail);
    case CrashKind::Duplicate:
        return d.modId.empty() ? std::string(T("Aynı mod birden fazla kez yüklü.")) : fmt(T("%s modu birden fazla kez yüklü."), d.modId);
    case CrashKind::MixinFail:
        return fmt(T("%s modu oyuna eklenirken hata verdi (mixin hatası). Bu sürümle ya da başka bir modla uyumsuz olabilir."),
                   d.modId.empty() ? std::string("?") : d.modId);
    case CrashKind::ModCrash: return fmt(T("Oyun çökerken %s modu iş başındaydı. En olası neden bu mod."), d.modId);
    case CrashKind::OutOfMemory: return T("Oyunun belleği yetmedi. Bellek ayarını artır.");
    case CrashKind::HeapTooBig: return T("Bellek ayarı bilgisayarın ayırabileceğinden fazla. Bellek ayarını düşür.");
    case CrashKind::WrongJava:
        return T("Java sürümü bu oyun ya da modlar için eski. Ayarlar sayfasında Java yolunu boşalt, launcher uygun Java'yı kendisi kullanır.");
    case CrashKind::GpuDriver: return fmt(T("Ekran kartı sürücüsü çöktü (%s). Ekran kartı sürücünü güncelle."), d.detail);
    default: return T("Çökmenin nedeni tanınamadı. Çökme raporunu açıp bakabilirsin.");
    }
}

void analyze(App& a, const GameExit& e) {
    const std::string rep = crash_latest_report(P(e.gameDir), e.startAt);
    const bool newReport = !rep.empty() && rep != a.cfg.lastCrashSeen;
    a.cfg.lastGameStart = 0;  // bu çalışma izlendi: sonraki açılışta yeniden aranmaz
    if (a.hunt.active && !a.hunt.done) {  // v7.7 Mod Avcısı turu: doktor penceresi yerine avın sonraki adımı
        if (newReport) a.cfg.lastCrashSeen = rep;
        config_save(a.cfg);
        const bool crashed = newReport || (e.waited && e.exitCode != 0);
        if (crashed || e.waited) return hunt_on_exit(a, crashed);
        a.huntAsk = true;  // çıkış kodu alınamadı: kullanıcıya sorulur
        return;
    }
    if (e.waited && e.exitCode == 0 && !newReport) {
        config_save(a.cfg);
        return a.add("Oyun kapandı.");
    }
    CrashDiag d = crash_analyze(crash_sources(P(e.gameDir), e.startAt, data_file("game_output.log"), e.outOffset),
                                e.exitCode);
    crash_resolve_jar(a.user_dir(), d);
    a.add("Oyun hata koduyla kapandı (" + std::to_string(e.exitCode) + "). Çökme doktoru: " + summary(d));
    if (!d.reportFile.empty()) a.cfg.lastCrashSeen = d.reportFile;
    config_save(a.cfg);
    if (!d.show) return;
    a.crash = d;
    a.crashOpen = true;
}

} // namespace

void watch_game(App& a, ProcHandle proc, long pid, const std::string& gameDir, long long startAt, long long outOffset) {
    a.cfg.lastGameStart = startAt;
    a.cfg.lastGameDir = gameDir;
    config_save(a.cfg);
    if (!proc) return;
    GameExit g;
    g.pid = pid, g.gameDir = gameDir, g.startAt = startAt, g.outOffset = outOffset;
    a.watch.start(proc, g);
}

void crash_poll(App& a) {
    for (const GameExit& e : a.watch.poll()) {
        analysis_on_exit(a, e);  // v4.0
        analyze(a, e);
        gfx_on_exit(a, e);       // v5.0: Vulkan açılış çökmesi (doktor imza bulamasa da pencere açılır)
        if (a.watch.running() == 0) a.discord_idle();  // v7.4
    }
}

void crash_check_previous(App& a) {
    if (a.cfg.lastGameStart <= 0 || a.cfg.lastGameDir.empty()) return;
    const std::string rep = crash_latest_report(P(a.cfg.lastGameDir), a.cfg.lastGameStart);
    if (rep.empty() || rep == a.cfg.lastCrashSeen) return;
    CrashDiag d = crash_analyze(crash_sources(P(a.cfg.lastGameDir), a.cfg.lastGameStart, {}, -1), -1);
    crash_resolve_jar(a.user_dir(), d);
    a.cfg.lastCrashSeen = rep;
    config_save(a.cfg);
    a.add("Önceki oyun çökmüş (" + rep + "). Çökme doktoru: " + summary(d));
    a.crash = d;
    a.crashOpen = true;
}

void crash_popup(App& a) {
    const char* title = T("Çökme Doktoru##crash");
    if (a.crashOpen && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    ImGui::SetNextWindowSize(ImVec2(620, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));
    const bool open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    if (!open) return;
    CrashDiag& d = a.crash;
    ImGui::PushFont(g_font.semi);
    ImGui::TextWrapped("%s", T("Oyun çöktü. Olası neden:"));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2));
    ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
    ImGui::TextWrapped("%s", summary(d).c_str());
    ImGui::PopStyleColor();
    if (d.kind == CrashKind::ModCrash && !d.detail.empty()) ImGui::TextDisabled("%s", d.detail.c_str());
    if (!d.jar.empty()) ImGui::TextDisabled("%s %s", T("Sorunlu mod dosyası:"), d.jar.c_str());
    else if (!d.modId.empty() && d.kind != CrashKind::MissingDep)
        ImGui::TextDisabled("%s", T("Bu mod senin mod klasöründe değil (modpack ya da profil modu)."));
    if (!d.source.empty()) ImGui::TextDisabled("%s %s", T("Kaynak:"), d.source.c_str());
    gfx_crash_buttons(a);
    // v7.7: sorunlu jar bulunamadıysa Mod Avcısı modları ikiye bölerek suçluyu kendisi bulur.
    if (d.jar.empty() && !a.hunt.active && hunt_possible(a)) {
        ImGui::Dummy(ImVec2(0, 4));
        muted_wrapped(T("Suçlu mod kesin değil. Mod Avcısı modlarını yarı yarıya kapatıp oyunu kendisi yeniden açar ve birkaç turda çökerten modu bulur. Av bitince her mod yerine geri konur."));
    }
    ImGui::Dummy(ImVec2(0, 6));

    bool close = false;
    if (!d.jar.empty()) {
        if (accent_button(T("Sorunlu modu devre dışı bırak"), ImVec2(0, 0))) {
            std::string err;
            if (crash_disable_jar(a.user_dir(), d.jar, err)) {
                a.add("Devre dışı bırakıldı (.disabled_by_ppl): " + d.jar + ". Modlar sayfasından geri alınabilir.");
                a.modsScanned = false;
                close = true;
            } else {
                a.add("Mod taşınamadı: " + err);
            }
        }
        ImGui::SameLine();
    }
    if ((d.kind == CrashKind::MissingDep || d.kind == CrashKind::WrongDep) && installable(d.depId)) {
        const std::string label = fmt(T("%s modunu Modrinth'ten kur"), d.depId);
        ImGui::BeginDisabled(a.job.busy());
        if (ImGui::Button(label.c_str())) {
            store_install_slug(a, d.depId);
            close = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
    }
    const bool more = d.kind == CrashKind::OutOfMemory && a.cfg.xmxMb < 16384;
    const bool less = d.kind == CrashKind::HeapTooBig && a.cfg.xmxMb > 1024;
    if (more || less) {
        if (accent_button(more ? T("Belleği 2 GB artır") : T("Belleği 2 GB düşür"), ImVec2(0, 0))) {
            a.cfg.xmxMb = more ? std::min(16384, a.cfg.xmxMb + 2048) : std::max(1024, a.cfg.xmxMb - 2048);
            config_save(a.cfg);
            a.add("Bellek: " + std::to_string(a.cfg.xmxMb) + " MB");
            close = true;
        }
        ImGui::SameLine();
    }
    if (d.jar.empty() && !a.hunt.active && hunt_possible(a)) {
        if (accent_button(T("Mod Avcısı ile çökerteni bul"), ImVec2(0, 0))) {
            close = true;
            hunt_start(a);
        }
        ImGui::SameLine();
    }
    if (!d.source.empty()) {
        if (ImGui::Button(T("Rapor klasörünü aç")) && !open_folder(P(d.source).parent_path())) a.add("Klasör açılamadı");
        ImGui::SameLine();
    }
    if (ImGui::Button(T("Kapat##crash"), ImVec2(120, 0))) close = true;
    if (close) {
        a.crashOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void disabled_by_ppl_card(App& a) {
    const std::vector<std::string> jars = crash_disabled_jars(a.user_dir());
    if (jars.empty()) return;
    ImGui::Dummy(ImVec2(0, 8));
    card_begin("##ppldisabled", T("Çökme doktorunun devre dışı bıraktığı modlar"),
               T("Bu modlar .disabled_by_ppl klasöründe, oyuna eklenmez. Sorun çözüldüyse geri al."));
    for (std::size_t i = 0; i < jars.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(jars[i].c_str());
        ImGui::SameLine();
        const bool back = ImGui::SmallButton(T("Geri al"));
        ImGui::PopID();
        if (back) {
            std::string err;
            if (crash_restore_jar(a.user_dir(), jars[i], err)) a.add("Geri alındı: " + jars[i]), a.modsScanned = false;
            else a.add("Geri alınamadı: " + err);
            break;
        }
    }
    card_end();
}

} // namespace hl

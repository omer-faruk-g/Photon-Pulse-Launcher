// gfx_apply.cpp — v5.0 grafik arka ucu: Performans sayfasındaki "Grafik Arka Ucu" seçicisi, OYNA öncesi hazırlık
// (26.4 options.txt, VulkanMod / Sodium / Iris jar'ları), oyun içi gerçek durumun okunması (hybridengine/backend.json)
// ve Vulkan açılış çökmesinden sonra OpenGL'e güvenli dönüş. Kare başına iş yok: dosya işleri yalnızca OYNA'da.
#include "app.h"
#include "gfx_probe.h"
#include "json.h"

namespace hl {
using namespace hl::ui;

namespace {

struct GfxUi {
    GfxProbeTask probe;
    bool         askVulkanMod = false;  // "VulkanMod kurulsun mu" onayı
    GfxRoute     lastRoute = GfxRoute::OpenGL;
    std::string  lastProbeKey;
    bool         offerRetry = false;    // çökme doktorunda "OpenGL ile tekrar dene"
    std::string  liveBackend;           // oyunun bildirdiği (backend.json)
    double       liveReadAt = -10;
};

GfxUi& ui_state() {
    static GfxUi s;
    return s;
}

std::string current_mc(const App& a) { return a.cfg.selMc.empty() ? std::string(kHomeMc) : a.cfg.selMc; }
bool        current_home(const App& a) { return a.cfg.catLegacy && a.cfg.selMc.empty(); }

GfxPlan plan_for(const App& a) {
    const GfxProbe p = ui_state().probe.done() ? ui_state().probe.result() : GfxProbe{};
    const bool vm = !gfx_find_mods(a.user_dir(), "vulkanmod").empty();
    return gfx_plan(gfx_pref_parse(a.cfg.graphicsBackend), current_mc(a), current_home(a), p,
                    !a.cfg.gfxVulkanBad.empty() && a.cfg.gfxVulkanBad == p.key(), vm);
}

// Kenara alınan jar'ı listeye ekler (geri getirmek için yalnızca PPL'in aldıkları).
void remember(App& a, const std::string& jar) {
    if (std::find(a.cfg.gfxDisabled.begin(), a.cfg.gfxDisabled.end(), jar) == a.cfg.gfxDisabled.end())
        a.cfg.gfxDisabled.push_back(jar);
}

void disable_mod(App& a, const char* modId, const char* why) {
    for (const std::string& jar : gfx_find_mods(a.user_dir(), modId)) {
        std::string err;
        if (crash_disable_jar(a.user_dir(), jar, err)) {
            remember(a, jar);
            a.add(std::string("Grafik arka ucu: ") + jar + " kenara alındı (" + why + ")");
        } else {
            a.add("Grafik arka ucu: " + jar + " kenara alınamadı: " + err);
        }
    }
}

// PPL'in kenara aldığı jar'lardan modId'ye ait olanları geri getirir.
void restore_mod(App& a, const char* modId) {
    const fs::path dis = disabled_by_ppl_dir(a.user_dir());
    std::vector<std::string> keep;
    for (const std::string& jar : a.cfg.gfxDisabled) {
        bool match = false;
        for (const ModInfo& m : scan_mods(dis))
            if (m.file == jar && m.id == modId) match = true;
        std::string err;
        if (match && crash_restore_jar(a.user_dir(), jar, err)) {
            a.add("Grafik arka ucu: " + jar + " geri getirildi");
            continue;
        }
        keep.push_back(jar);
    }
    a.cfg.gfxDisabled = keep;
}

} // namespace

bool gfx_probe_ready(GfxProbe& out) {
    if (!ui_state().probe.done()) return false;
    out = ui_state().probe.result();
    return true;
}

void gfx_start_probe(App& a) { ui_state().probe.start(a.wakeFn ? std::function<void()>(a.wakeFn) : nullptr); }

void gfx_prepare_mods(App& a) {
    if (current_home(a)) return;
    const GfxPlan p = plan_for(a);
    const GfxPref pref = gfx_pref_parse(a.cfg.graphicsBackend);
    const std::size_t before = a.cfg.gfxDisabled.size();
    if (p.route == GfxRoute::VulkanMod) {
        if (gfx_find_mods(a.user_dir(), "vulkanmod").empty()) restore_mod(a, "vulkanmod");
        if (gfx_find_mods(a.user_dir(), "vulkanmod").empty()) {
            a.add("VulkanMod bu kategoride kurulu değil. Ayarlar > Performans > Grafik Arka Ucu'ndan Vulkan'ı yeniden seç. Oyun OpenGL ile açılıyor.");
            return;
        }
        if (pref == GfxPref::Vulkan) {  // VulkanMod Sodium ve Iris ile birlikte çalışmaz
            disable_mod(a, "sodium", "VulkanMod ile uyumsuz");
            disable_mod(a, "iris", "VulkanMod ile uyumsuz");
        }
    } else if (gfx_vulkanmod_available(current_mc(a))) {
        if (pref == GfxPref::OpenGL) disable_mod(a, "vulkanmod", "OpenGL seçildi");
        restore_mod(a, "sodium");
        restore_mod(a, "iris");
    }
    if (a.cfg.gfxDisabled.size() != before || before) config_save(a.cfg);
}

void gfx_on_launch(App& a, const LaunchTarget& t) {
    GfxUi& s = ui_state();
    const GfxPlan p = plan_for(a);
    s.lastRoute = p.route;
    s.lastProbeKey = s.probe.done() ? s.probe.result().key() : "";
    s.offerRetry = false;
    s.liveBackend.clear();
    if (!p.note.empty()) a.add("Grafik arka ucu: " + p.note);
    if (p.writeOptions && !t.home) {
        bool changed = false;
        std::string err;
        if (!options_set(P(t.gameDir) / "options.txt", kGfxOptionKey, gfx_option_value(p.route), changed, err))
            a.add("Grafik arka ucu yazılamadı: " + err);
        else if (changed)
            a.add(std::string("Grafik arka ucu: ") + gfx_route_name(p.route) + " (options.txt)");
    }
    std::error_code ec;
    fs::remove(P(t.gameDir) / "hybridengine" / "backend.json", ec);  // eski oturumun bilgisi görünmesin
}

void gfx_on_exit(App& a, const GameExit& e) {
    GfxUi& s = ui_state();
    if (s.lastRoute != GfxRoute::Vulkan || !e.waited || e.exitCode == 0) return;
    if (static_cast<long long>(std::time(nullptr)) - e.startAt > 90) return;  // açılış çökmesi değil
    std::error_code ec;
    if (fs::exists(P(e.gameDir) / "hybridengine" / "backend.json", ec)) return;  // oyun Vulkan'la açılmıştı
    s.offerRetry = true;
    if (!s.lastProbeKey.empty() && a.cfg.gfxVulkanBad != s.lastProbeKey) {
        a.cfg.gfxVulkanBad = s.lastProbeKey;  // Otomatik mod bu sürücüde artık OpenGL kullanır
        config_save(a.cfg);
    }
    a.add("Oyun Vulkan ile açılırken kapandı. Otomatik mod bu sürücüde bundan sonra OpenGL kullanacak.");
    if (!a.crashOpen) {  // doktor imza bulamadıysa da "OpenGL ile tekrar dene" görünsün
        a.crash = CrashDiag{};
        a.crash.kind = CrashKind::Unknown;
        a.crash.exitCode = e.exitCode;
        a.crashOpen = true;
    }
}

// Çökme doktoru penceresinde: Vulkan açılış çökmesinden sonra tek tıkla OpenGL ile yeniden dene.
void gfx_crash_buttons(App& a) {
    GfxUi& s = ui_state();
    if (!s.offerRetry) return;
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::TextWrapped("%s", T("Oyun Vulkan ile açılırken çöktü. OpenGL ile yeniden denenebilir."));
    if (accent_button(T("OpenGL ile tekrar dene"), ImVec2(220, 0))) {
        if (a.cfg.graphicsBackend == "vulkan") a.cfg.graphicsBackend = "opengl";
        config_save(a.cfg);
        s.offerRetry = false;
        a.crashOpen = false;
        ImGui::CloseCurrentPopup();
        a.play();
    }
}

// Oyna sayfası: seçili sürüm için planlanan, oyun açıkken de oyunun bildirdiği grafik motoru.
// v6.3 Pro Client vitrin rozeti: etkin kategorinin açılacağı grafik motoru ("Vulkan" / "OpenGL" / "Vulkan (VulkanMod)").
const char* gfx_route_label(const App& a) { return gfx_route_name(plan_for(a).route); }

void gfx_play_status(App& a) {
    GfxUi& s = ui_state();
    std::string line = std::string(T("Grafik motoru:")) + " " + gfx_route_name(plan_for(a).route);
    if (a.watch.running() > 0) {
        if (ImGui::GetTime() - s.liveReadAt > 2.0) {  // oyun açıkken en çok 2 sn'de bir okunur
            s.liveReadAt = ImGui::GetTime();
            std::string text;
            Json j;
            if (read_text(P(a.cfg.gameDir) / "hybridengine" / "backend.json", text) && json_parse(text, j)) {
                s.liveBackend = j["backend"].str();
                const std::string d = j["detail"].str();
                if (!d.empty()) s.liveBackend += " (" + d + ")";
            }
        }
        if (!s.liveBackend.empty()) line = std::string(T("Oyundaki grafik motoru:")) + " " + s.liveBackend;
    }
    hint(line.c_str());
}

// v7.1 Ayarlar > Performans: Yerleşik Grafik Motoru (hibrit Vulkan arazi, 1.21.7-1.21.8 + Sodium) ve donanım bekçisi.
static void engine_card(App& a) {
    GfxUi& s = ui_state();
    card_begin("##motor", T("Yerleşik Grafik Motoru"),
               T("Hibrit Vulkan: tam blok yüzlerini kendi Vulkan çizicimiz çizer (GPU'da eleme, tek dolaylı çizim), geri kalanını Sodium. Deneysel. Hata olursa oyun kendiliğinden OpenGL'e döner, çökme sonrası açılış güvenli kipte olur."));
    const char* const names[] = {T("Otomatik"), T("Yerleşik Vulkan (hibrit)"), T("OpenGL")};
    int cur = a.cfg.gfxEngine == "hybridvk" ? 1 : a.cfg.gfxEngine == "opengl" ? 2 : 0;
    row(T("Grafik motoru"));
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##gfxeng", names[cur])) {
        for (int i = 0; i < 3; ++i)
            if (ImGui::Selectable(names[i], i == cur) && i != cur) {
                a.cfg.gfxEngine = i == 1 ? "hybridvk" : i == 2 ? "opengl" : "auto";
                config_save(a.cfg);
            }
        ImGui::EndCombo();
    }
    std::string probe = T("sürüyor");
    if (s.probe.done()) {
        const GfxProbe p = s.probe.result();
        probe = p.ok() ? (p.hybridOk ? std::string(T("uygun")) + " (" + p.hybridText + ")"
                                     : std::string(T("uygun değil")) + " (" + p.hybridText + ")")
                       : gfx_probe_summary(p);
    }
    hint((std::string(T("Hibrit Vulkan yoklaması:")) + " " + probe).c_str());
    hint(T("Otomatik bu sürümde OpenGL (Sodium) kullanır: hibrit hattın kazancı henüz gerçek donanımda ölçülmedi. Yalnızca 1.21.7-1.21.8 HybridEngine profilinde, Windows ve Linux'ta çalışır. macOS ve Android'de kapalı."));
    bool changed = false;
    row(T("Uyarlanır FPS hedefi"));
    changed |= ImGui::Checkbox("##adapt", &a.cfg.perfAdaptive);
    row(T("Pilde 30 FPS"));
    changed |= ImGui::Checkbox("##bat", &a.cfg.perfBattery);
    row(T("VRR sınırı (tazeleme - 3)"));
    changed |= ImGui::Checkbox("##vrr", &a.cfg.perfVrr);
    row(T("Çift GPU: yüksek performans"));
    changed |= ImGui::Checkbox("##gpuhigh", &a.cfg.gpuHigh);
    row(T("Düşük duraklamalı GC (ZGC)"));
    changed |= ImGui::Checkbox("##zgc", &a.cfg.zgc);
    if (changed) config_save(a.cfg);
    card_end();
}

// Ayarlar > Performans: Grafik Arka Ucu seçicisi.
void gfx_card(App& a) {
    engine_card(a);
    GfxUi& s = ui_state();
    card_begin("##grafik", T("Grafik Arka Ucu"),
               T("Otomatik önerilir: 26.4 ve sonrasında sürücü uygunsa Vulkan, değilse OpenGL. HybridEngine oyundaki gerçek çiziciyi kendisi algılar."));
    const char* const names[] = {T("Otomatik (Önerilen)"), T("Vulkan"), T("OpenGL")};
    const GfxPref pref = gfx_pref_parse(a.cfg.graphicsBackend);
    int cur = pref == GfxPref::Vulkan ? 1 : pref == GfxPref::OpenGL ? 2 : 0;
    row(T("Grafik Arka Ucu"));
    ImGui::SetNextItemWidth(kCtrlW);
    if (ImGui::BeginCombo("##gfx", names[cur])) {
        for (int i = 0; i < 3; ++i)
            if (ImGui::Selectable(names[i], i == cur) && i != cur) {
                const std::string mc = current_mc(a);
                if (i == 1 && gfx_vulkanmod_available(mc) && gfx_find_mods(a.user_dir(), "vulkanmod").empty()) {
                    s.askVulkanMod = true;  // önce onay: VulkanMod kurulacak
                } else {
                    a.cfg.graphicsBackend = i == 1 ? "vulkan" : i == 2 ? "opengl" : "auto";
                    config_save(a.cfg);
                }
            }
        ImGui::EndCombo();
    }
    const GfxPlan p = plan_for(a);
    hint((std::string(T("Seçili sürüm")) + " (" + current_mc(a) + "): " + gfx_route_name(p.route) +
          (p.note.empty() ? std::string() : ". " + p.note)).c_str());
    hint((std::string(T("Vulkan yoklaması:")) + " " + (s.probe.done() ? gfx_probe_summary(s.probe.result()) : std::string(T("sürüyor")))).c_str());
    if (!a.cfg.gfxVulkanBad.empty()) {
        row("");
        if (ImGui::Button(T("Vulkan çökme kaydını sıfırla"))) {
            a.cfg.gfxVulkanBad.clear();
            config_save(a.cfg);
        }
    }
    card_end();

    const char* title = T("VulkanMod kurulsun mu?##vkmod");
    if (s.askVulkanMod && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(520);
        ImGui::TextWrapped("%s", T("Bu sürümde Vulkan, VulkanMod ile çalışır. VulkanMod Modrinth'ten bu kategoriye kurulacak (SHA-512 doğrulamalı). Sodium ve Iris VulkanMod ile uyumsuz olduğu için OYNA'da kenara alınır ve OpenGL'e dönünce geri getirilir. HybridEngine çizim özellikleri VulkanMod'da pasif kalır."));
        ImGui::PopTextWrapPos();
        if (accent_button(T("Kur ve Vulkan'ı seç"), ImVec2(200, 0))) {
            a.cfg.graphicsBackend = "vulkan";
            config_save(a.cfg);
            store_install_slug(a, "vulkanmod");
            s.askVulkanMod = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Vazgeç"), ImVec2(120, 0))) {
            s.askVulkanMod = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

} // namespace hl

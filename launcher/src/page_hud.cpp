// page_hud.cpp — v3.3 PvP HUD: Oyna sayfasındaki "HUD Modülleri" kartı ve seçimlerin oyuna aktarılması.
// Seçimler launcher.json'a kaydedilir; OYNA'da (yalnızca HybridEngine profili) hybridengine.properties'e hud.* olarak
// yazılır. Mod bu anahtarları mixin aşamasında okur: kapalı modülün mixin'i hiç uygulanmaz, sınıfı yüklenmez.
#include "app.h"
#include "quickplay.h"

namespace hl {
using namespace hl::ui;

void write_hud_props(App& a) {
    const fs::path path = a.eng_path();
    std::error_code ec;
    if (!a.eng.load(path) && fs::exists(path, ec)) return a.add("hybridengine.properties okunamadı; HUD ayarı yazılmadı");
    char zf[16];
    std::snprintf(zf, sizeof(zf), "%.2f", a.cfg.zoomFactor);
    const std::pair<const char*, std::string> want[] = {
        {"hud.fps", a.cfg.hudFps ? "true" : "false"},  {"hud.cps", a.cfg.hudCps ? "true" : "false"},
        {"hud.ping", a.cfg.hudPing ? "true" : "false"}, {"hud.zoom", a.cfg.hudZoom ? "true" : "false"},
        {"hud.zoomKey", a.cfg.zoomKey},                 {"hud.zoomFactor", zf},
        {"hud.backend", a.cfg.hudBackend ? "true" : "false"}, {"gfx.backend", a.cfg.graphicsBackend},  // v5.0
        {"fairplay.enabled", a.cfg.fairPlay ? "true" : "false"},  // v6.3 PPL Fair-Play
        {"gfx.engine", a.cfg.gfxEngine},  // v7.1 Yerleşik Grafik Motoru + donanım bekçisi
        {"perf.adaptiveCap", a.cfg.perfAdaptive ? "true" : "false"}, {"perf.batteryGuard", a.cfg.perfBattery ? "true" : "false"},
        {"perf.vrr", a.cfg.perfVrr ? "true" : "false"}};  // v6.3 PPL Fair-Play (yalnızca LAN dünyası)
    bool dirty = false;
    for (const auto& [k, v] : want)
        if (a.eng.get(k, "") != v) a.eng.set(k, v), dirty = true;
    for (const auto& [k, v] : music_props(a))  // v7.3 Müzik Merkezi: oyun içi kutu, kısayollar, köprü portu/anahtarı
        if (a.eng.get(k, "") != v) a.eng.set(k, v), dirty = true;
    for (const auto& [k, v] : quick_props(a.cfg.quick, a.cfg.analysis))  // v4.0 kısa komutlar + Mod FPS Analizi
        if (a.eng.get(k, "") != v) a.eng.set(k, v), dirty = true;
    if (const Category* c = category_active(a.cfg); c && a.eng.get("ppl.category", "") != c->name)  // benchmark kartı
        a.eng.set("ppl.category", c->name), dirty = true;
    if (!dirty) return;
    if (!a.eng.save(path)) return a.add("hybridengine.properties yazılamadı; HUD ayarı oyuna aktarılmadı");
    std::string on;
    if (a.cfg.hudFps) on += " FPS";
    if (a.cfg.hudCps) on += " CPS";
    if (a.cfg.hudPing) on += " Ping";
    if (a.cfg.hudZoom) on += " Zoom(" + a.cfg.zoomKey + ")";
    a.add("HUD modülleri:" + (on.empty() ? std::string(" hepsi kapalı") : on));
}

void hud_card(App& a) {
    const bool home = active_target(a.cfg).home || !a.cfg.catLegacy;  // v4.0: HybridEngine kurulan her kategoride
    card_begin("##hud", T("HUD Modülleri"),
               T("Yalnızca işaretli modüller oyunda çalışır. İşaretsiz modül oyuna hiç yüklenmez, FPS'e etkisi sıfırdır. Değişiklik bir sonraki OYNA'da geçerli olur."));
    ImGui::BeginDisabled(!home);
    bool changed = false;
    changed |= ImGui::Checkbox(T("FPS Sayacı"), &a.cfg.hudFps);
    ImGui::SameLine(0, 28);
    changed |= ImGui::Checkbox(T("CPS Sayacı (Sol / Sağ tık)"), &a.cfg.hudCps);
    ImGui::SameLine(0, 28);
    changed |= ImGui::Checkbox(T("Ping Göstergesi"), &a.cfg.hudPing);
    ImGui::SameLine(0, 28);
    changed |= ImGui::Checkbox(T("Akıcı Optik Zoom"), &a.cfg.hudZoom);
    ImGui::SameLine(0, 28);
    changed |= ImGui::Checkbox(T("Mod FPS Analizi"), &a.cfg.analysis);  // v4.0: sonuç Ayarlar > Performans
    ImGui::SameLine(0, 28);
    changed |= ImGui::Checkbox(T("Grafik Motoru"), &a.cfg.hudBackend);  // v5.0: "Backend: Vulkan" satırı
    if (a.cfg.hudZoom) {
        row(T("Zoom tuşu"));
        static char key[24] = {0};
        static std::string shown;
        if (shown != a.cfg.zoomKey) std::snprintf(key, sizeof(key), "%s", a.cfg.zoomKey.c_str()), shown = a.cfg.zoomKey;
        ImGui::SetNextItemWidth(140);
        ImGui::InputText("##zoomkey", key, sizeof(key), ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (valid_zoom_key(key)) {
                a.cfg.zoomKey = key;
                changed = true;
            } else {
                a.add(std::string("Geçersiz zoom tuşu: ") + key + " (A-Z, 0-9, F1-F12, LEFT_ALT, MOUSE4 ...)");
                shown.clear();
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", T("A-Z, 0-9, F1-F12, LEFT_ALT, MOUSE4, MOUSE5"));
        row(T("Yakınlaştırma"));
        ImGui::SetNextItemWidth(kCtrlW);
        ImGui::SliderFloat("##zoomx", &a.cfg.zoomFactor, 1.5f, 50.f, "%.1fx", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
        hint(T("Tuşa basılı tutunca yakınlaşır. Oyunda fare tekerleği yakınlığı değiştirir, fare hassasiyeti yakınlığa göre düşer."));
    }
    ImGui::EndDisabled();
    if (!home) hint(T("Bu kategoride HUD modülleri yalnızca 1.21.7 (HybridEngine) sürümünde çalışır. Diğer sürümler için yeni bir kategori aç."));
    if (changed) config_save(a.cfg);
    card_end();
}

} // namespace hl

// page_hud.cpp — v3.3 PvP HUD: Oyna sayfasındaki "HUD Modülleri" kartı ve seçimlerin oyuna aktarılması.
// Seçimler launcher.json'a kaydedilir; OYNA'da (yalnızca HybridEngine profili) hybridengine.properties'e hud.* olarak
// yazılır. Mod bu anahtarları mixin aşamasında okur: kapalı modülün mixin'i hiç uygulanmaz, sınıfı yüklenmez.
#include "app.h"

#include <algorithm>
#include <cstring>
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
        {"hud.watermark", a.cfg.hudWatermark ? "true" : "false"},  // 7.6 sol alttaki küçük PPL filigranı
        {"fairplay.enabled", a.cfg.fairPlay ? "true" : "false"},  // v6.3 PPL Fair-Play
        {"gfx.engine", a.cfg.gfxEngine},  // v7.1 Yerleşik Grafik Motoru + donanım bekçisi
        {"perf.adaptiveCap", a.cfg.perfAdaptive ? "true" : "false"}, {"perf.batteryGuard", a.cfg.perfBattery ? "true" : "false"},
        {"perf.vrr", a.cfg.perfVrr ? "true" : "false"}};  // v6.3 PPL Fair-Play (yalnızca LAN dünyası)
    bool dirty = false;
    for (const auto& [k, v] : want)
        if (a.eng.get(k, "") != v) a.eng.set(k, v), dirty = true;
    for (const char* id : kHudExtraIds) {  // v7.4 genişletilmiş HUD (konumları oyun içi düzenleyici yazar, burada dokunulmaz)
        const bool on = std::find(a.cfg.hudExtra.begin(), a.cfg.hudExtra.end(), id) != a.cfg.hudExtra.end();
        const std::string k = std::string("hud.") + id, v = on ? "true" : "false";
        if (a.eng.get(k, "") != v) a.eng.set(k, v), dirty = true;
    }
    if (a.eng.get("hud.editKey", "") != a.cfg.hudEditKey) a.eng.set("hud.editKey", a.cfg.hudEditKey), dirty = true;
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
    for (const auto& id : a.cfg.hudExtra) on += " " + id;
    a.add("HUD modülleri:" + (on.empty() ? std::string(" hepsi kapalı") : on));
}

void hud_card(App& a) {
    const bool home = active_target(a.cfg).home || !a.cfg.catLegacy;  // v4.0: HybridEngine kurulan her kategoride
    card_begin("##hud", T("HUD Modülleri"),
               T("Yalnızca işaretli modüller oyunda çalışır. İşaretsiz modül oyuna hiç yüklenmez, FPS'e etkisi sıfırdır. Değişiklik bir sonraki OYNA'da geçerli olur."));
    ImGui::BeginDisabled(!home);
    bool changed = false;
    // Kart darsa satır kaydırılır (yan yana 7 kutu 1280 px pencerede sığmıyor, sondakiler kırpılıyordu).
    bool first = true;
    auto box = [&](const char* label, bool* v) {
        const float w = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x;
        if (!first) {
            const float x = ImGui::GetItemRectMax().x + 28.f;
            if (x + w <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) ImGui::SameLine(0, 28);
        }
        first = false;
        return ImGui::Checkbox(label, v);
    };
    changed |= box(T("FPS Sayacı"), &a.cfg.hudFps);
    changed |= box(T("CPS Sayacı (Sol / Sağ tık)"), &a.cfg.hudCps);
    changed |= box(T("Ping Göstergesi"), &a.cfg.hudPing);
    changed |= box(T("Akıcı Optik Zoom"), &a.cfg.hudZoom);
    changed |= box(T("Mod FPS Analizi"), &a.cfg.analysis);   // v4.0: sonuç Ayarlar > Performans
    changed |= box(T("Grafik Motoru"), &a.cfg.hudBackend);   // v5.0: "Backend: Vulkan" satırı
    changed |= box(T("PPL filigranı"), &a.cfg.hudWatermark);  // 7.6: sol alt köşede küçük "PPL"
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Oyunda sol alt köşede çok küçük, yarı saydam bir PPL yazısı. Kayıtlara ve yayınlara gömülür, F1'de de görünür."));
    {  // v7.4 genişletilmiş HUD: metin + grafik modülleri, oyun içinde sürükle-bırak
        ImGui::Spacing();
        ImGui::TextDisabled("%s", T("Ek modüller"));
        const char* names[9] = {T("Koordinat"), T("Yön"), T("Saat"), T("Oyun günü"), T("Hız"), T("RAM"),
                                T("Zırh durumu"), T("İksir süreleri"), T("Tuş göstergesi")};
        for (int i = 0; i < 9; ++i) {
            auto it = std::find(a.cfg.hudExtra.begin(), a.cfg.hudExtra.end(), kHudExtraIds[i]);
            bool on = it != a.cfg.hudExtra.end();
            if (i % 5) ImGui::SameLine(0, 28);
            if (ImGui::Checkbox((std::string(names[i]) + "##hx" + std::to_string(i)).c_str(), &on)) {
                if (on) a.cfg.hudExtra.push_back(kHudExtraIds[i]);
                else a.cfg.hudExtra.erase(it);
                changed = true;
            }
        }
        row(T("Düzenleyici tuşu"));
        static char ek[24] = {0};
        static std::string ekShown;
        if (ekShown != a.cfg.hudEditKey) std::snprintf(ek, sizeof(ek), "%s", a.cfg.hudEditKey.c_str()), ekShown = a.cfg.hudEditKey;
        ImGui::SetNextItemWidth(140);
        ImGui::InputText("##hudeditkey", ek, sizeof(ek), ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_CharsNoBlank);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            if (valid_zoom_key(ek) && std::strncmp(ek, "MOUSE", 5) != 0) {
                a.cfg.hudEditKey = ek;
                changed = true;
            } else {
                a.add(std::string("Geçersiz düzenleyici tuşu: ") + ek + " (A-Z, 0-9, F1-F12, RIGHT_SHIFT ...)");
                ekShown.clear();
            }
        }
        hint(T("Oyunda bu tuşa basınca HUD düzenleyici açılır: modülleri fareyle sürükle, tekerlekle büyüt/küçült, sağ tıkla otomatik konuma al. Konumlar kaydedilir. Sürükle-bırak, zırh, iksir ve tuş göstergesi 1.21.7-1.21.8'de çalışır. Metin modülleri diğer HybridEngine sürümlerinde sol üst sütunda görünür."));
    }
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

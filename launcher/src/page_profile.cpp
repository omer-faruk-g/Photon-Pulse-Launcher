// page_profile.cpp — v6.3 Performans sayfası "Donanım profili" kartı: gfx yoklaması + çekirdek + RAM'den kademe
// önerir. Hiçbir ayar kendiliğinden değişmez; yalnızca "Uygula" önerilen değerleri render/hybridengine
// properties dosyalarına yazar (oyun açıksa canlı değişiklik oyunun kendi dosya izleyicisine kalır).
#include <thread>

#include "app.h"
#include "gfx_profile.h"
#include "gfx_select.h"

namespace hl {
using namespace hl::ui;

void gfx_profile_card(App& a) {
    GfxProbe probe;
    const bool ready = gfx_probe_ready(probe);
    GfxProfileIn in;
    in.probeOk = ready && probe.ok();
    in.software = ready && probe.software;
    in.device = in.probeOk ? probe.device : std::string();
    in.cores = std::thread::hardware_concurrency();
    in.ramMb = total_ram_mb();
    in.macos = is_macos();
    const GfxProfile p = gfx_profile_pick(in);

    card_begin("##profil", T("Donanım profili"),
               T("Ekran kartı, işlemci ve RAM'e göre başlangıç ayarı önerir. Yalnızca Uygula'ya basınca yazılır. Son kararı oyundaki F9 ölçümü verir."));
    row(T("Önerilen kademe"));
    ImGui::TextColored(kAccent, "%s", T(gfx_tier_name(p.tier)));
    if (p.integrated) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", T("(tümleşik GPU)"));
    }
    hint(Ts(p.reason).c_str());
    std::string vals;
    for (const auto& kv : p.render) vals += (vals.empty() ? "" : ", ") + kv.first + "=" + kv.second;
    for (const auto& kv : p.engine) vals += ", " + kv.first + "=" + kv.second;
    hint(vals.c_str());
    hint((std::string(T("Görüş mesafesi önerisi (oyun ayarlarından):")) + " " + std::to_string(p.viewDistance) + " " +
          T("chunk")).c_str());
    row("");
    ImGui::BeginDisabled(!ready);
    if (accent_button(T("Uygula"), ImVec2(140, 0))) {
        for (const auto& kv : p.render) commit_prop(a, a.render, a.render_path(), kv.first, kv.second);
        for (const auto& kv : p.engine) commit_prop(a, a.eng, a.eng_path(), kv.first, kv.second);
        a.add(std::string("Donanım profili uygulandı: ") + gfx_tier_name(p.tier));
    }
    ImGui::EndDisabled();
    if (!ready) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", T("Vulkan yoklaması sürüyor"));
    }
    card_end();
}

} // namespace hl

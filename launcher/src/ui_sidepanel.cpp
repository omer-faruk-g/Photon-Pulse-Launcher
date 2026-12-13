// ui_sidepanel.cpp — v6.3 Pro Client sağ paneli: yavaşça dönen 3B karakter/skin önizlemesi (fareyle tutunca durur,
// "Hareketi azalt" açıksa sabit), altında donanım özeti ve son F9 benchmark sonucu.
// Dönüş yalnızca pencere odaktayken ve oyun kapalıyken 30 kare/sn ister. Oyun açıkken launcher zaten duraklar.
#include <chrono>
#include <thread>

#include "app.h"
#include "gfx_select.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;
namespace {

struct LastBench {
    std::string gameDir;
    bool        wasRunning = false, have = false;
    BenchResult r;
};

const BenchResult* last_bench(App& a) {
    static LastBench s;
    const bool running = a.watch.running() > 0;
    if (s.gameDir != a.cfg.gameDir || (s.wasRunning && !running)) {  // kategori değişti ya da oyun kapandı
        s.gameDir = a.cfg.gameDir, s.have = false;
        const std::vector<fs::path> files = bench_new_files(P(a.cfg.gameDir), "");
        std::string text, err;
        if (!files.empty() && read_text(files.back(), text)) s.have = bench_parse(text, s.r, err);
    }
    s.wasRunning = running;
    return s.have ? &s.r : nullptr;
}

void kv(const char* k, const std::string& v) {
    ImGui::TextDisabled("%s", k);
    ImGui::SameLine(122);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(v.empty() ? "-" : v.c_str());
    ImGui::PopTextWrapPos();
}

} // namespace

void side_panel(App& a) {
    // ---- 3B karakter ----
    card_begin("##karakter", nullptr);
    ImGui::PushFont(g_font.semi);
    ImGui::TextUnformatted(a.cfg.username.c_str());
    ImGui::PopFont();
    const float w = ImGui::GetContentRegionAvail().x;
    const bool spin = !reduce_motion() && !fx::paused() && !(ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsWindowHovered());
    if (spin) {
        a.skin.yaw += ImGui::GetIO().DeltaTime * 0.55f;  // ~11 sn'de bir tur
        fx::wake_at(ImGui::GetTime() + 1.0 / 30.0);
    }
    a.skin.draw_preview(ImVec2(w, std::min(320.f, w * 1.25f)));
    card_end();

    // ---- Sistem ----
    card_begin("##sistem", T("Sistem"));
    static const std::string cpu = cpu_name();
    const unsigned cores = std::thread::hardware_concurrency();
    kv(T("İşlemci"), cpu + (cores ? "  (" + std::to_string(cores) + " " + T("çekirdek") + ")" : ""));
    GfxProbe probe;
    kv(T("Ekran kartı"), gfx_probe_ready(probe) && probe.ok() ? probe.device : std::string(T("yoklanıyor")));
    const long long ram = total_ram_mb();
    kv(T("Bellek"), ram > 0 ? std::to_string((ram + 512) / 1024) + " GB" : "");
    card_end();

    // ---- Son F9 benchmark ----
    card_begin("##sonbench", T("Son F9 Benchmark"));
    if (const BenchResult* r = last_bench(a)) {
        ImGui::PushFont(g_font.title);
        ImGui::TextColored(kAccentHi, "%.0f", r->avgFps);
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", T("ort. FPS"));
        char low[64];
        std::snprintf(low, sizeof(low), "%.0f FPS", r->low1Fps);
        kv(T("%1 düşük"), low);
        kv(T("Çizici"), r->renderer + (r->backendDetail.empty() ? "" : " (" + r->backendDetail + ")"));
        kv(T("Tarih"), r->time);
    } else {
        muted_wrapped(T("Henüz benchmark yok. Oyunda F9 ile ölç, sonuç burada görünür."));
    }
    card_end();
}

} // namespace hl

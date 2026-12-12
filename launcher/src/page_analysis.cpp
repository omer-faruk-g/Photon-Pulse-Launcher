// page_analysis.cpp — v4.0 Mod FPS Analizi: oyun kapanınca analiz sonucunu okur, kartları üretir ve Performans
// sayfasında en çok FPS yiyen modları raporlar. Ölçüm oyunda modun işidir ve yalnızca kutu tikliyken çalışır.
#include "app.h"
#include "benchwatch.h"
#include "ui_chart.h"
#include "ui_fx.h"

namespace hl {
using namespace hl::ui;

namespace {

void log_events(App& a, const std::vector<BenchEvent>& ev) {
    for (const auto& e : ev) {
        if (e.card.empty()) a.add("Benchmark kartı oluşturulamadı: " + e.err);
        else a.add("Benchmark kartı kaydedildi: " + U(e.card) + " (" + e.summary + ")"), a.lastCard = U(e.card);
    }
}

} // namespace

void bench_watch_start(App& a, const std::string& gameDir) {
    static void (*wake)() = nullptr;
    if (a.wakeFn) wake = a.wakeFn;
    a.benchWatch.start(P(gameDir), a.cfg.accent, wake);
}

void bench_poll(App& a) { log_events(a, a.benchWatch.poll()); }

void analysis_on_exit(App& a, const GameExit& e) {
    log_events(a, a.benchWatch.poll());
    a.benchWatch.stop();
    log_events(a, bench_process(P(e.gameDir), a.cfg.accent));  // izleme kaçırdıysa (ör. oyun aynı anda kapandı)
    const fs::path f = P(e.gameDir) / "hybridengine" / "analysis" / "last.json";
    std::error_code ec;
    if (!fs::exists(f, ec)) return;
    const auto mt = std::chrono::duration_cast<std::chrono::seconds>(fs::last_write_time(f, ec).time_since_epoch()).count();
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now().time_since_epoch()).count();
    if (ec || now - mt > static_cast<long long>(std::time(nullptr)) - e.startAt + 5) return;  // önceki oyunlardan kalan
    std::string text, err;
    BenchResult r;
    if (!read_text(f, text) || !bench_parse(text, r, err)) return a.add("Mod FPS Analizi okunamadı: " + U(f));
    a.analysis = r, a.analysisDir = e.gameDir;
    if (r.mods.empty()) return a.add("Mod FPS Analizi: belirgin mod yükü bulunmadı.");
    a.add("Mod FPS Analizi: en çok FPS yiyen mod " + r.mods[0].name + " (" + fmt2(static_cast<float>(r.mods[0].ms)) +
          " ms/kare). Ayrıntı: Ayarlar > Performans.");
}

void analysis_card(App& a) {
    card_begin("##analiz", T("Mod FPS Analizi"),
               T("Kutu tikliyken oyun, kurulu modların kare süresine etkisini örnekleyerek ölçer. Tikli değilse oyunda hiçbir ölçüm çalışmaz. Sonuç oyun kapanınca burada görünür."));
    const bool engine = active_target(a.cfg).home || !a.cfg.catLegacy;
    ImGui::BeginDisabled(!engine);
    if (ImGui::Checkbox(T("Mod FPS Analizi"), &a.cfg.analysis)) config_save(a.cfg);
    ImGui::EndDisabled();
    ImGui::SameLine(0, 18);
    ImGui::TextDisabled("%s", T("Kart tuşu oyunda: F9 (benchmark kartını hemen kaydeder)"));
    const BenchResult& r = a.analysis;
    if (!r.frametimes.empty()) {  // v5.1: son oturumun kare süresi eğrisi
        ImGui::Dummy(ImVec2(0, 2));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        auto legend = [&](ImVec4 c, const char* label) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float y = p.y + ImGui::GetTextLineHeight() * 0.5f;
            dl->AddLine(ImVec2(p.x, y), ImVec2(p.x + 18, y), ImGui::GetColorU32(c), 2.f);
            ImGui::Dummy(ImVec2(24, 0));
            ImGui::SameLine(0, 0);
            ImGui::TextDisabled("%s", label);
        };
        ImGui::PushFont(g_font.semi);
        ImGui::TextUnformatted(T("Kare süresi"));
        ImGui::PopFont();
        ImGui::SameLine(0, 18);
        legend(kLight ? kAccentInk : kAccentHi, T("Ortalama"));
        ImGui::SameLine(0, 18);
        legend(kSecond, T("En kötü kare"));
        frametime_chart("##karesuresi", r.frametimes, ImVec2(0, 190));
        muted_wrapped(T("Saniye başına ortalama ve en kötü kare süresi. Düşük ve düz eğri akıcı oyun demektir, terakota tepeler takılmalardır."));
    }
    if (r.mods.empty()) {
        ImGui::TextDisabled("%s", T("Henüz analiz sonucu yok."));
    } else {
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::Text("%s  %.1f ms  ·  %lld %s", T("Ortalama kare süresi"), r.frameMs, r.samples, T("örnek"));
        if (!r.renderer.empty())  // v5.0: analizin yapıldığı grafik motoru
            ImGui::TextDisabled("%s %s%s", T("Grafik motoru:"), r.renderer.c_str(),
                                r.backendDetail.empty() ? "" : (" (" + r.backendDetail + ")").c_str());
        const double top = std::max(0.01, r.mods.front().ms);
        if (ImGui::BeginTable("##analizt", 3, ImGuiTableFlags_SizingStretchProp)) {
            for (std::size_t i = 0; i < r.mods.size() && i < 10; ++i) {
                const ModCost& m = r.mods[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(m.name.c_str());
                ImGui::TableNextColumn();
                char over[32];
                std::snprintf(over, sizeof(over), "%.2f ms", m.ms);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, i == 0 ? kAccentHi : kAccent);
                ImGui::ProgressBar(static_cast<float>(m.ms / top), ImVec2(-1, 0), over);
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%.0f%%", m.share * 100);
            }
            ImGui::EndTable();
        }
        hint(T("Değerler örneklemeye dayalı tahmindir. Başka iş parçacığında çalışan işler (ör. chunk derleme) daha az görünür."));
    }
    ImGui::Dummy(ImVec2(0, 4));
    if (!a.analysis.mods.empty() || a.analysis.avgFps > 0) {
        if (fx::button(T("Kartı oluştur"), ImVec2(0, 0), true, Icon::Download)) {
            BenchResult r2 = a.analysis;
            if (r2.cpu.empty()) r2.cpu = cpu_name();
            std::time_t t = std::time(nullptr);
            char name[48];
            std::strftime(name, sizeof(name), "%Y%m%d-%H%M%S", std::localtime(&t));
            const fs::path out = bench_card_path(P(a.analysisDir.empty() ? a.cfg.gameDir : a.analysisDir), fs::path(std::string(name) + ".json"));
            std::string err;
            if (bench_card_png(r2, a.cfg.accent, out, err)) a.add("Kart kaydedildi: " + U(out)), a.lastCard = U(out);
            else a.add("Kart oluşturulamadı: " + err);
        }
        ImGui::SameLine();
    }
    if (fx::button(T("Ekran görüntüleri klasörü"), ImVec2(0, 0), false, Icon::Folder)) {
        const fs::path dir = P(a.cfg.gameDir) / "screenshots";
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (!open_folder(dir)) a.add("Klasör açılamadı: " + U(dir));
    }
    if (!a.lastCard.empty()) muted_wrapped((Ts("Son kart: ") + a.lastCard).c_str());
    card_end();
}

} // namespace hl

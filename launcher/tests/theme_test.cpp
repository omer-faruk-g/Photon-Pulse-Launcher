// theme_test.cpp — v5.1 görsel kimlik birim testleri (pencere/GPU yok):
//  1) Kontrast: iki temada gövde/ikincil metin >= 4,5:1, her vurgunun metin tonu >= 4,5:1, vurgu üstündeki yazı >= 3:1.
//  2) launcher.json göçü: v5.0 ve v6.2 dosyaları -> v6.3 Karbon + Aurora (eski kullanıcı sihirbazı görmez), ilk açılış.
//  3) Önerilen bellek, zemin/bulanıklık pikselleri, kare süresi serisi (okuma, seyreltme, eksen).
//  4) Sıfır FPS kuralı: duraklatılmışken geçişler anında biter, kare istenmez (ImGui bağlamı, pencere yok).
//  5) T("...") metinlerinde ';' yok (tools/gen_i18n.cmake listeyi böler).
#include <cmath>
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "benchcard.h"
#include "category.h"
#include "launch.h"
#include "platform.h"
#include "ui.h"
#include "ui_chart.h"
#include "ui_fx.h"

// ui_backdrop.cpp GL ister: testte doku yok.
namespace hl::ui::fx {
void backdrop_invalidate() {}
void frost(ImDrawList*, ImVec2, ImVec2, float) {}
void backdrop(ImDrawList*, ImVec2, ImVec2) {}
} // namespace hl::ui::fx

namespace {

int g_fail = 0;
void check(bool ok, const std::string& what) {
    if (!ok) ++g_fail, std::printf("HATA: %s\n", what.c_str());
}

using namespace hl;
using namespace hl::ui;

void test_contrast() {
    // Kullanıcının verdiği renklerin ölçülen değerleri (plan belgesindeki tablo).
    check(contrast(hex_color(0x2D3142), hex_color(0xFAF8F5)) > 12.f, "#2D3142 / #FAF8F5 > 12");
    check(contrast(hex_color(0x8BA888), hex_color(0xFAF8F5)) < 3.f, "adacayi kremde metin olamaz (< 3)");
    check(contrast(hex_color(0xF4F1EA), hex_color(0x181A20)) > 15.f, "#F4F1EA / #181A20 > 15");
    for (int t = 0; t < kThemeCount; ++t) {
        for (int a = 0; a < kAccentCount; ++a) {
            const Palette p = make_palette(t, a);
            const std::string tag = std::string(kThemes[t].key) + "/" + kAccents[a].key;
            const ImVec4 card = over(p.card, p.bg);  // kart camı zemin üstünde
            check(contrast(p.text, p.bg) >= 7.f && contrast(p.text, card) >= 7.f, tag + " govde metni >= 7");
            check(contrast(p.muted, p.bg) >= 4.5f && contrast(p.muted, card) >= 4.5f, tag + " ikincil metin >= 4,5");
            check(contrast(p.accentInk, p.bg) >= 4.5f, tag + " vurgu metin tonu >= 4,5");
            check(contrast(p.secondInk, p.bg) >= 4.5f, tag + " terakota metin tonu >= 4,5");
            check(contrast(p.onAccent, p.accent) >= 3.f, tag + " vurgu ustundeki yazi >= 3");
            check(contrast(p.ok, p.bg) >= 4.5f && contrast(p.warn, p.bg) >= 4.5f, tag + " durum renkleri >= 4,5");
        }
    }
    // v6.3 Pro Client: Karbon #0F1115 zemin, #171A21 kart, Aurora #10B981 -> #06B6D4.
    const Palette carbon = make_palette(0, 0), night = make_palette(1, 0);
    check(std::fabs(carbon.bg.x - 0x0F / 255.f) < 0.01f && std::fabs(night.bg.x - 0x18 / 255.f) < 0.01f, "zeminler");
    check(std::fabs(carbon.card.x - 0x17 / 255.f) < 0.01f && std::fabs(carbon.card.z - 0x21 / 255.f) < 0.01f, "Karbon kart #171A21");
    check(std::fabs(carbon.accent.y - 0xB9 / 255.f) < 0.01f && std::fabs(carbon.accent2.z - 0xD4 / 255.f) < 0.01f,
          "Aurora gecisi #10B981 -> #06B6D4");
    const Palette half = blend(carbon, night, 0.5f);
    check(half.bg.x > carbon.bg.x && half.bg.x < night.bg.x, "tema gecisi karisimi");
    check(kThemeCount == 2 && theme_index("carbon") == 0 && theme_index("obsidian") == 1 && theme_index("daylight") == 0 &&
              theme_index("bilinmez") == 0 && accent_index("aurora") == 0 && accent_index("sage") == 1 &&
              accent_index("violet") == 5 && accent_index(nullptr) == 0,
          "tema/vurgu anahtarlari (krem tema kaldirildi)");
}

void test_migration() {
    std::error_code ec;
    fs::remove(config_path(), ec);
    Config fresh;
    std::string err;
    check(!config_load(fresh, err) && !fresh.onboarded && fresh.theme == "carbon" && fresh.accent == "aurora",
          "ilk acilis: sihirbaz acik, Karbon, Aurora");
    // v5.0 launcher.json: theme yok, accent photon
    write_text(config_path(), "{\n  \"username\": \"Eski\",\n  \"accent\": \"photon\"\n}\n");
    Config old;
    check(config_load(old, err) && old.onboarded && !old.themeHintSeen && old.accent == "aurora" && old.theme == "carbon",
          "v5.0 dosyasi: photon -> Aurora, Karbon, sihirbaz yok, serit bir kez");
    // v5.1-v6.2 dosyası: krem tema + adaçayı -> Karbon + Aurora; elle seçilen photon korunur.
    write_text(config_path(), "{\n  \"theme\": \"daylight\",\n  \"accent\": \"sage\",\n  \"onboarded\": true,\n  \"themeHintSeen\": true\n}\n");
    Config v51;
    check(config_load(v51, err) && v51.theme == "carbon" && v51.accent == "aurora" && v51.onboarded && !v51.themeHintSeen,
          "v6.2 dosyasi: daylight -> Karbon, sage -> Aurora, serit bir kez");
    write_text(config_path(), "{\n  \"theme\": \"obsidian\",\n  \"accent\": \"photon\",\n  \"onboarded\": true\n}\n");
    Config ph;
    check(config_load(ph, err) && ph.theme == "carbon" && ph.accent == "photon", "v6.2: elle secilen photon korunur");
    write_text(config_path(), "{\n  \"accent\": \"ruby\"\n}\n");
    Config ruby;
    check(config_load(ruby, err) && ruby.accent == "ruby", "bilerek secilen vurgu korunur");
    // v5.1 gidiş-dönüş
    Config c = old;
    c.theme = "obsidian", c.accent = "photon", c.reduceMotion = true, c.themeHintSeen = true;
    check(config_save(c), "launcher.json yazildi");
    Config r;
    check(config_load(r, err) && r.theme == "obsidian" && r.accent == "photon" && r.reduceMotion && r.onboarded && r.themeHintSeen,
          "v6.3 alanlari geri yuklendi (ui63 sonrasi Sakin Gece secimi korunur)");
    write_text(config_path(), "{\n  \"theme\": \"obsidian\",\n  \"onboarded\": false\n}\n");
    Config again;
    check(config_load(again, err) && !again.onboarded, "sihirbaz tamamlanmadiysa yine acilir");
    // v7.1 motor seçimi ve performans anahtarları
    check(again.gfxEngine == "auto" && again.gpuHigh && !again.zgc && again.perfAdaptive && again.perfBattery && !again.perfVrr,
          "v7.1 varsayilanlar");
    Config v71 = again;
    v71.gfxEngine = "hybridvk", v71.gpuHigh = false, v71.zgc = true, v71.perfAdaptive = false, v71.perfBattery = false,
    v71.perfVrr = true;
    check(config_save(v71), "v7.1 yazildi");
    Config v71r;
    check(config_load(v71r, err) && v71r.gfxEngine == "hybridvk" && !v71r.gpuHigh && v71r.zgc && !v71r.perfAdaptive &&
              !v71r.perfBattery && v71r.perfVrr, "v7.1 gidis-donus");
    write_text(config_path(), "{\n  \"gfxEngine\": \"metal\"\n}\n");
    Config bad;
    check(config_load(bad, err) && bad.gfxEngine == "auto", "v7.1 bilinmeyen motor -> Otomatik");
    fs::remove(config_path(), ec);
}

void test_pixels() {
    check(suggested_xmx_mb(0) == 4096 && suggested_xmx_mb(4096) == 2048 && suggested_xmx_mb(8192) == 3072 &&
              suggested_xmx_mb(16 * 1024) == 4096 && suggested_xmx_mb(64 * 1024) == 6144,
          "onerilen bellek");
    std::vector<unsigned> px;
    const Palette p = make_palette(0, 0);
    backdrop_pixels(64, 40, p, px);
    check(px.size() == 64u * 40u, "zemin piksel sayisi");
    auto r = [](unsigned v) { return static_cast<int>(v & 0xFF); };
    auto g = [](unsigned v) { return static_cast<int>((v >> 8) & 0xFF); };
    const unsigned corner = px[63], centre = px[20 * 64 + 20];
    auto bl = [](unsigned v) { return static_cast<int>((v >> 16) & 0xFF); };
    check(g(corner) >= g(centre), "sag ustte vurgu lekesi (yesil daha yuksek)");
    check(bl(px[39 * 64 + 0]) >= bl(px[0]), "sol altta camgobegi lekesi");
    (void)r;
    std::vector<unsigned> flat(32 * 32, 0xFF204060u);
    blur_pixels(flat, 32, 32, 3, 3);
    bool same = true;
    for (unsigned v : flat) same = same && v == 0xFF204060u;
    check(same, "duz renk bulaniklikta degismez");
    std::vector<unsigned> spot(32 * 32, 0xFF000000u);
    spot[16 * 32 + 16] = 0xFFFFFFFFu;
    blur_pixels(spot, 32, 32, 2, 3);
    check(r(spot[16 * 32 + 16]) < 255 && r(spot[16 * 32 + 18]) > 0, "nokta bulaniklikla yayilir");
}

void test_frametimes() {
    std::string json = "{\"frameMs\":7,\"mods\":[],\"frametimes\":[[6.5,9.1],[7,30],[\"x\",1],[-1,2],[8,4]]}";
    BenchResult r;
    std::string err;
    check(bench_parse(json, r, err), "analiz okundu");
    check(r.frametimes.size() == 3 && r.frametimes[1].worst == 30.f && r.frametimes[2].worst == 8.f, "seri: bozuk noktalar atlandi, en kotu >= ortalama");
    std::vector<FramePoint> big(1000);
    for (std::size_t i = 0; i < big.size(); ++i) big[i] = FramePoint{5.f, i == 500 ? 80.f : 6.f};
    const auto d = chart_downsample(big, 100);
    float worst = 0;
    for (const auto& p : d) worst = std::max(worst, p.worst);
    check(d.size() == 100 && std::fabs(d[3].avg - 5.f) < 0.01f && worst == 80.f, "seyreltme ortalamayi ve takilmayi korur");
    check(chart_ymax(big) == 20.f, "tek takilma ekseni ezmez (en az 20 ms)");
    std::vector<FramePoint> slow(50, FramePoint{40.f, 45.f});
    check(chart_ymax(slow) >= 52.f && chart_ymax(slow) <= 200.f, "yavas oturumda eksen buyur");
}

void test_pause() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // imgui.ini yazılmasın
    io.DisplaySize = ImVec2(800, 600);
    io.DeltaTime = 1.f / 60.f;
    io.Fonts->Build();
    style();
    theme_apply("carbon", "aurora", false);
    auto frame = [&](auto&& body) {
        ImGui::NewFrame();
        fx::begin_frame();
        theme_tick();
        ImGui::Begin("t");
        body();
        ImGui::End();
        ImGui::Render();
    };
    // Duraklatılmamış: tween hedefe yaklaşırken kare ister; süreli geçiş de.
    fx::set_paused(false);
    frame([] { fx::tween("##a", 0.f); });
    frame([] { fx::tween("##a", 1.f); });
    check(fx::animating(), "tween surerken kare istenir");
    const double t0 = ImGui::GetTime();
    float pr = 1.f;
    frame([&] { pr = fx::progress(t0, fx::kFade); });
    check(pr < 1.f && fx::wake_in() <= 0.0, "150 ms gecis surerken kare istenir");
    // Oyun açık (duraklatıldı): her şey anında biter, hiç kare istenmez.
    fx::set_paused(true);
    theme_apply("obsidian", "aurora", true);
    check(std::fabs(kBg.x - 0x18 / 255.f) < 0.01f, "duraklatilmisken tema aninda uygulanir");
    frame([&] {
        fx::tween("##a", 0.f);
        pr = fx::progress(ImGui::GetTime(), fx::kFade);
    });
    check(!fx::animating() && pr == 1.f && fx::wake_in() > 1e6, "oyun acikken animasyon yok, dongu uyur (0 FPS)");
    // Animasyonlu tema geçişi 150 ms içinde biter.
    fx::set_paused(false);
    theme_apply("carbon", "aurora", true);
    check(std::fabs(kBg.x - 0x18 / 255.f) < 0.01f, "gecis basinda eski renkler");
    for (int i = 0; i < 15; ++i) frame([] {});
    check(std::fabs(kBg.x - 0x0F / 255.f) < 0.01f, "150 ms sonra yeni tema");
    ImGui::DestroyContext();
}

void test_semicolons() {
    const std::regex re("[^A-Za-z0-9_]Ts?\\(\"([^\"]*)\"\\)");
    int files = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(LAUNCHER_SRC, ec)) {
        const auto ext = e.path().extension().string();
        if (ext != ".cpp" && ext != ".h") continue;
        std::ifstream f(e.path(), std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string text = ss.str();
        for (std::sregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it)
            check((*it)[1].str().find(';') == std::string::npos, e.path().filename().string() + ": T(\"...\") icinde ';' var");
        ++files;
    }
    check(files > 20, "kaynak klasoru okunamadi");
}

} // namespace

int main() {
    test_contrast();
    test_migration();
    test_pixels();
    test_frametimes();
    test_pause();
    test_semicolons();
    std::printf("theme_test: %s (%d hata)\n", g_fail == 0 ? "tum testler gecti" : "BASARISIZ", g_fail);
    return g_fail == 0 ? 0 : 1;
}

// benchcard_test.cpp — v4.0 benchmark kartı: mod JSON'unun okunması, PNG kartın üretilmesi (boyut, piksel), yeni
// dosya taraması ve CPU adı. Ağ ve GPU yok. İsteğe bağlı: argv[1] verilirse kart oraya da yazılır (göz kontrolü).
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <string>

#include "benchcard.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

int main(int argc, char** argv) {
    const fs::path root = fs::temp_directory_path() / "ppl_benchcard_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    const std::string json = R"({"version":1,"time":"2026-12-12 10:41","mc":"1.21.8","loader":"fabric","renderer":"OpenGL","backend":"Vulkan","backendDetail":"NVIDIA",
      "gpu":"NVIDIA GeForce RTX 3060/PCIe/SSE2","cpu":"AMD Ryzen 5 5600X 6-Core Processor","category":"PvP","player":"Steve",
      "avgFps":412.6,"peakFps":655,"low1Fps":238.2,"frameMs":2.42,"seconds":60,"samples":14820,
      "mods":[{"id":"iris","name":"Iris","ms":0.31,"share":0.12},{"id":"sodium","name":"Sodium","ms":0.84,"share":0.35},
              {"id":"bad","ms":-1},{"id":"entityculling","name":"EntityCulling","ms":0.12,"share":0.05}]})";
    BenchResult r;
    std::string err;
    check(bench_parse(json, r, err), "bench json okundu");
    check(r.mc == "1.21.8" && r.category == "PvP" && r.avgFps > 412 && r.low1Fps > 238 && r.samples == 14820, "alanlar");
    check(r.mods.size() == 3 && r.mods[0].id == "sodium" && r.mods[2].id == "entityculling", "modlar suresine gore, gecersiz atlandi");
    check(r.renderer == "Vulkan" && r.backendDetail == "NVIDIA", "v5.0 grafik motoru alani (backend > renderer)");
    BenchResult r3;
    check(bench_parse(R"({"avgFps":90,"renderer":"OpenGL"})", r3, err) && r3.renderer == "OpenGL" && r3.backendDetail.empty(),
          "eski kart: yalnizca renderer");
    BenchResult r2;
    check(bench_parse(R"({"avgFps":200})", r2, err) && r2.frameMs > 4.99 && r2.frameMs < 5.01, "kare suresi FPS'ten");
    check(!bench_parse("[1,2]", r2, err) && !bench_parse("{bozuk", r2, err), "bozuk json reddedildi");

    const fs::path png = root / "screenshots" / "kart.png";
    const bool made = bench_card_png(r, "emerald", png, err);
    check(made, ("kart cizildi " + err).c_str());
    int w = 0, h = 0, n = 0;
    unsigned char* img = made ? stbi_load(png.string().c_str(), &w, &h, &n, 3) : nullptr;
    check(img && w == 1200 && h == 630, "kart 1200x630 PNG");
    if (img) {
        long bright = 0, accent = 0;
        for (int i = 0; i < w * h; ++i) {
            const unsigned char* p = img + i * 3;
            bright += p[0] > 200 && p[1] > 200 && p[2] > 200;
            accent += p[1] > 150 && p[0] < 80 && p[2] < 160;  // zümrüt
        }
        check(bright > 3000, "metin cizildi (acik pikseller)");
        check(accent > 2000, "vurgu rengi kullanildi");
        stbi_image_free(img);
    }
    if (argc > 1) {
        bench_card_png(r, "photon", argv[1], err);
        BenchResult empty;
        empty.avgFps = 61.2, empty.mc = "26.4", empty.renderer = "Vulkan";
        bench_card_png(empty, "ruby", std::string(argv[1]) + ".bos.png", err);
    }

    // yeni dosya taraması
    write_text(root / "g" / "hybridengine" / "bench" / "20261212-104100.json", "{}");
    write_text(root / "g" / "hybridengine" / "bench" / "20261212-090000.json", "{}");
    write_text(root / "g" / "hybridengine" / "bench" / "notlar.txt", "x");
    auto files = bench_new_files(root / "g", "20261212-100000.json");
    check(files.size() == 1 && files[0].filename() == "20261212-104100.json", "yalnizca yeni bench dosyalari");
    check(bench_new_files(root / "g", "").size() == 2, "hepsi (ilk calisma)");
    check(bench_card_path(root / "g", files[0]).filename() == "ppl-bench-20261212-104100.png", "kart dosya adi");
    std::printf("cpu: %s\n", cpu_name().c_str());

    // v7.1: hat etiketi ve OpenGL'e göre kazanç
    const fs::path g2 = root / "g2", bd = g2 / "hybridengine" / "bench";
    write_text(bd / "20261215-100000.json", R"J({"mc":"1.21.8","avgFps":100,"pipeline":"OpenGL (Sodium)"})J");
    write_text(bd / "20261215-101000.json", R"J({"mc":"1.21.7","avgFps":50,"pipeline":"OpenGL (Sodium)"})J");
    write_text(bd / "20261215-102000.json", R"J({"mc":"1.21.8","avgFps":300})J");  // eski sürüm: hat yok, sayılmaz
    write_text(bd / "20261215-110000.json", R"J({"mc":"1.21.8","avgFps":125,"pipeline":"Hibrit Vulkan (arazi)","culledPct":41.5})J");
    BenchResult hy;
    std::string ht;
    check(read_text(bd / "20261215-110000.json", ht) && bench_parse(ht, hy, err) && hy.pipeline == "Hibrit Vulkan (arazi)" &&
              hy.culledPct > 41 && hy.culledPct < 42, "v7.1 hat alanlari");
    check(bench_compare(g2, bd / "20261215-110000.json", hy) && hy.hasGain && hy.gainPct > 24.9 && hy.gainPct < 25.1,
          "v7.1 kazanc: ayni MC surumundeki onceki OpenGL olcumu (+25%)");
    BenchResult o;
    check(read_text(bd / "20261215-100000.json", ht) && bench_parse(ht, o, err) && !bench_compare(g2, bd / "20261215-100000.json", o) &&
              !o.hasGain, "v7.1 OpenGL olcumu kendisiyle karsilastirilmaz");
    BenchResult first = hy;
    check(!bench_compare(g2, bd / "20261215-090000.json", first) && !first.hasGain, "v7.1 onceki OpenGL yok: kazanc yok");
    check(bench_card_png(hy, "emerald", root / "hibrit.png", err), "v7.1 hibrit kart cizildi");
    if (argc > 1) bench_card_png(hy, "emerald", std::string(argv[1]) + ".hibrit.png", err);

    fs::remove_all(root, ec);
    std::printf("benchcard: %s (%d hata)\n", g_fail ? "BASARISIZ" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}

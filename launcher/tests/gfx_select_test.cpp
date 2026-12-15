// gfx_select_test.cpp — v5.0 grafik arka ucu (launcher): tercih x sürüm x yoklama tablosu, yoklama JSON'u,
// 26.4 options.txt düzenlemesi, mod klasöründe VulkanMod/Sodium tanıma ve --gfx-probe alt süreci (test ikilisi
// kendini alt süreç olarak çalıştırır; sistemde Vulkan varsa gerçek sürücü, yoksa "Vulkan yok" yolu).
#define STB_IMAGE_IMPLEMENTATION  // modscan.cpp jar okuyucusunun inflate'ı (stbi_zlib)
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "gfx_probe.h"
#include "gfx_select.h"
#include "perf_args.h"
#include <algorithm>
#include "mrpack.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static void plans() {
    GfxProbe ok;
    ok.status = 0, ok.device = "NVIDIA GeForce RTX 3060", ok.driver = "NVIDIA", ok.api = "1.3.280", ok.driverInfo = "551.23";
    GfxProbe none;
    none.status = 1;
    GfxProbe soft = ok;
    soft.software = true;
    GfxProbe pending;  // status -1

    check(gfx_pref_parse("vulkan") == GfxPref::Vulkan && gfx_pref_parse("opengl") == GfxPref::OpenGL &&
              gfx_pref_parse("x") == GfxPref::Auto && std::strcmp(gfx_pref_str(GfxPref::Auto), "auto") == 0,
          "tercih ayristirma");
    check(gfx_builtin_vulkan("26.4") && gfx_builtin_vulkan("26.4.1") && gfx_builtin_vulkan("27.1") &&
              !gfx_builtin_vulkan("1.21.11") && !gfx_builtin_vulkan(""), "26.4+ yerlesik Vulkan");
    check(gfx_vulkanmod_available("1.21.4") && gfx_vulkanmod_available("1.21.11") && !gfx_vulkanmod_available("1.21.8"),
          "VulkanMod surumleri");

    GfxPlan p = gfx_plan(GfxPref::Auto, "26.4", false, ok, false, false);
    check(p.route == GfxRoute::Vulkan && p.writeOptions && p.note.empty(), "26.4 Otomatik + iyi surucu: Vulkan");
    p = gfx_plan(GfxPref::Auto, "26.4", false, none, false, false);
    check(p.route == GfxRoute::OpenGL && p.writeOptions && !p.note.empty(), "26.4 Otomatik + Vulkan yok: OpenGL + not");
    p = gfx_plan(GfxPref::Auto, "26.4", false, soft, false, false);
    check(p.route == GfxRoute::OpenGL, "26.4 Otomatik + yazilim surucu: OpenGL");
    p = gfx_plan(GfxPref::Auto, "26.4", false, ok, true, false);
    check(p.route == GfxRoute::OpenGL && !p.note.empty(), "26.4 Otomatik + onceki Vulkan cokmesi: OpenGL");
    p = gfx_plan(GfxPref::Auto, "26.4", false, pending, false, false);
    check(p.route == GfxRoute::Vulkan, "26.4 Otomatik + yoklama bitmedi: Minecraft varsayilani");
    p = gfx_plan(GfxPref::Vulkan, "26.4", false, none, false, false);
    check(p.route == GfxRoute::Vulkan && !p.note.empty(), "26.4 Vulkan zorla + yoklama basarisiz: uyari");
    p = gfx_plan(GfxPref::OpenGL, "26.4", false, ok, false, false);
    check(p.route == GfxRoute::OpenGL && p.writeOptions, "26.4 OpenGL");

    p = gfx_plan(GfxPref::Vulkan, "1.21.4", false, ok, false, false);
    check(p.route == GfxRoute::VulkanMod && p.vulkanModNeeded && !p.writeOptions, "1.21.4 Vulkan: VulkanMod");
    p = gfx_plan(GfxPref::Auto, "1.21.11", false, ok, false, false);
    check(p.route == GfxRoute::OpenGL, "1.21.11 Otomatik: OpenGL");
    p = gfx_plan(GfxPref::Auto, "1.21.11", false, ok, false, true);
    check(p.route == GfxRoute::VulkanMod && !p.vulkanModNeeded, "1.21.11 Otomatik + kullanicinin VulkanMod'u: dokunulmaz");
    p = gfx_plan(GfxPref::Vulkan, "1.21.8", false, ok, false, false);
    check(p.route == GfxRoute::OpenGL && !p.note.empty(), "1.21.8 Vulkan: yok, OpenGL + not");
    p = gfx_plan(GfxPref::Vulkan, "1.21.7", true, ok, false, false);
    check(p.route == GfxRoute::OpenGL && !p.writeOptions, "kurulum profili: her zaman OpenGL");
}

static void probe_json() {
    GfxProbe p;
    check(gfx_probe_parse(R"J({"status":0,"statusText":"ok","devices":1,"device":"llvmpipe (LLVM 20)","api":"1.4.318",
        "driver":"Mesa lavapipe","driverInfo":"Mesa 25.2","caps":255,"software":true})J", p) &&
              p.ok() && p.software && p.driver == "Mesa lavapipe" && p.key() == "llvmpipe (LLVM 20)|Mesa lavapipe|Mesa 25.2",
          "yoklama JSON");
    check(!gfx_probe_parse("bozuk", p) && !gfx_probe_parse("{}", p), "bozuk yoklama JSON reddedilir");
    check(gfx_probe_parse(R"({"status":100})", p) && !p.ok() && !gfx_probe_summary(p).empty(), "cokme durumu");
    // v7.1 hibrit alanları
    check(gfx_probe_parse(R"J({"status":0,"devices":1,"device":"RTX","hybrid":31,"hybridOk":true,"hybridText":"hazir"})J", p) &&
              p.hybridOk && p.hybridText == "hazir", "v7.1 hibrit uygun");
    check(gfx_probe_parse(R"J({"status":0,"devices":1,"device":"Intel"})J", p) && !p.hybridOk, "v7.1 eski yoklama: hibrit kapali");
}

static void perf() {
    check(perf_bg_threads(0) == 0 && perf_bg_threads(1) == 1 && perf_bg_threads(8) == 4 && perf_bg_threads(32) == 8,
          "v7.1 arka plan is parcacigi siniri");
    Config c;
    const auto a = perf_jvm_args(c, 12);
    auto has = [&](const std::string& s) { return std::find(a.begin(), a.end(), s) != a.end(); };
    check(has("-Dmax.bg.threads=6") && has("-XX:ParallelGCThreads=6") && has("-XX:ConcGCThreads=3"), "v7.1 JVM sinirlari");
    check(!a.empty() && a[0].rfind("-Dhybridengine.vkcache=", 0) == 0 && a[0].find("vk_shader_cache") != std::string::npos,
          "v7.1 VkPipelineCache klasoru veri dizininde");
    check(perf_jvm_args(c, 0).size() == 1, "cekirdek bilinmiyor: yalnizca onbellek");
    c.gpuHigh = false;
    check(perf_apply_gpu_preference(c, "/usr/bin/java").empty(), "cift GPU kapali: dokunulmaz");
}

static void options(const fs::path& root) {
    const fs::path f = root / "options.txt";
    // 26.4.jar'dan okunan gerçek anahtar ve değerler (sabit yanlış değişirse test yakalar).
    check(std::string(kGfxOptionKey) == "preferredGraphicsBackend", "26.4 options.txt anahtari");
    check(std::string(gfx_option_value(GfxRoute::Vulkan)) == "\"vulkan\"" &&
              std::string(gfx_option_value(GfxRoute::OpenGL)) == "\"opengl\"", "26.4 options.txt degerleri");
    bool changed = false;
    std::string err;
    check(options_set(f, kGfxOptionKey, "\"vulkan\"", changed, err) && changed, "options.txt yokken olusturulur");
    std::string t;
    read_text(f, t);
    check(t == std::string(kGfxOptionKey) + ":\"vulkan\"\n", "tek satir");
    write_text(f, "version:4440\r\nfov:0.5\r\n" + std::string(kGfxOptionKey) + ":\"opengl\"\r\nlang:tr_tr\r\n" +
                      std::string(kGfxOptionKey) + ":\"opengl\"\r\n");
    check(options_set(f, kGfxOptionKey, "\"vulkan\"", changed, err) && changed, "deger degisti");
    read_text(f, t);
    check(t == "version:4440\r\nfov:0.5\r\n" + std::string(kGfxOptionKey) + ":\"vulkan\"\r\nlang:tr_tr\r\n",
          "diger satirlar ve CRLF korunur, yinelenen satir silinir");
    check(options_set(f, kGfxOptionKey, "\"vulkan\"", changed, err) && !changed, "degisiklik yoksa yazilmaz");
}

static void mods(const fs::path& root) {
    const fs::path dir = root / "mods";
    fs::create_directories(dir);
    std::string err;
    auto jar = [&](const char* file, const char* id) {
        const std::string fmj = std::string(R"({"schemaVersion":1,"id":")") + id + R"(","version":"1.0","name":")" + id + "\"}";
        return zip_write(dir / file, {{"fabric.mod.json", {}, fmj}}, err);
    };
    check(jar("VulkanMod_1.21.4-0.5.5.jar", "vulkanmod") && jar("sodium-fabric-0.6.jar", "sodium") && jar("x.jar", "lithium"),
          "sahte jar'lar");
    const auto vm = gfx_find_mods(dir, "vulkanmod");
    check(vm.size() == 1 && vm[0] == "VulkanMod_1.21.4-0.5.5.jar", "VulkanMod jar'i kimlikten bulunur");
    check(gfx_find_mods(dir, "iris").empty() && gfx_find_mods(root / "yok", "sodium").empty(), "olmayan mod/klasor");
}

static void child() {
    const GfxProbe p = gfx_probe_run(10000);
    std::printf("     alt surec yoklamasi: %s\n", gfx_probe_summary(p).c_str());
    check(p.status != 100, "--gfx-probe alt sureci calisti ve JSON yazdi");
    std::string t;
    check(read_text(data_file("gfx-probe.json"), t) && t.find("\"status\"") != std::string::npos, "gfx-probe.json (v6.1: veri klasöründe)");
}

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--gfx-probe") == 0) return gfx_probe_child(P(argv[2]));
    const fs::path root = fs::temp_directory_path() / "ppl_gfx_select_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    plans();
    probe_json();
    perf();
    options(root);
    mods(root);
    child();
    fs::remove_all(root, ec);
    std::printf("gfx_select_test: %s (%d hata)\n", g_fail ? "BASARISIZ" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}

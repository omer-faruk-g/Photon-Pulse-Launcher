// crashdoc_test.cpp — v3.3 çökme doktoru: gerçek biçimli Fabric Loader / Minecraft / JVM çıktılarında imza tanıma,
// kaynak seçimi (bu çalışmaya ait rapor), jar eşleme ve .disabled_by_ppl taşımaları; launcher.json HUD alanları.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

#include "crashdoc.h"
#include "launch.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

// Sıkıştırmasız (stored) tek dosyalı zip: fabric.mod.json içeren sahte mod jar'ı.
static std::uint32_t crc32(const std::string& s) {
    std::uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : s) {
        c ^= b;
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static void put16(std::string& o, unsigned v) { o += char(v & 255), o += char((v >> 8) & 255); }
static void put32(std::string& o, std::uint32_t v) { put16(o, v & 0xFFFF), put16(o, v >> 16); }
static std::string make_jar(const std::string& name, const std::string& data) {
    std::string z;
    const std::uint32_t crc = crc32(data);
    put32(z, 0x04034b50), put16(z, 20), put16(z, 0), put16(z, 0), put16(z, 0), put16(z, 0);
    put32(z, crc), put32(z, data.size()), put32(z, data.size()), put16(z, name.size()), put16(z, 0);
    z += name + data;
    const std::uint32_t cd = z.size();
    put32(z, 0x02014b50), put16(z, 20), put16(z, 20), put16(z, 0), put16(z, 0), put16(z, 0), put16(z, 0);
    put32(z, crc), put32(z, data.size()), put32(z, data.size()), put16(z, name.size());
    put16(z, 0), put16(z, 0), put16(z, 0), put16(z, 0), put32(z, 0), put32(z, 0);
    z += name;
    const std::uint32_t cdSize = z.size() - cd;
    put32(z, 0x06054b50), put16(z, 0), put16(z, 0), put16(z, 1), put16(z, 1), put32(z, cdSize), put32(z, cd), put16(z, 0);
    return z;
}
static std::string mod_json(const std::string& id) {
    return "{\"schemaVersion\":1,\"id\":\"" + id + "\",\"version\":\"1.0\",\"name\":\"" + id + "\",\"depends\":{}}";
}

static void age(const fs::path& p, int seconds) {
    fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::seconds(seconds));
}

int main() {
    // ---- Fabric Loader bağımlılık çözümü ----
    const std::string fabricMissing =
        "[main/ERROR]: Incompatible mods found!\n"
        "net.fabricmc.loader.impl.FormattedException: Some of your mods are incompatible with the game or each other!\n"
        "A potential solution has been determined, this may resolve your problem:\n"
        "\t - Install fabric-api, any version.\n"
        "More details:\n"
        "\t - Mod 'Mod Menu' (modmenu) 14.0.0 requires any version of fabric-api, which is missing!\n";
    CrashDiag d = crash_analyze_text(fabricMissing);
    check(d.kind == CrashKind::MissingDep && d.modId == "modmenu" && d.depId == "fabric-api", "eksik bagimlilik (any version of id)");

    d = crash_analyze_text("\t - Mod 'Sodium Extra' (sodium-extra) 0.6.0 requires version 0.6.x of mod 'Sodium (Fork)' (sodium), which is missing!\n");
    check(d.kind == CrashKind::MissingDep && d.modId == "sodium-extra" && d.depId == "sodium", "eksik bagimlilik (mod 'Ad' (id))");

    d = crash_analyze_text("\t - Mod 'Sodium Extra' (sodium-extra) 0.5.4 requires version 0.5.x of mod 'Sodium' (sodium), but only the wrong version is present: 0.6.13!\n");
    check(d.kind == CrashKind::WrongDep && d.depId == "sodium" && d.detail == "0.6.13", "yanlis bagimlilik surumu");

    d = crash_analyze_text("\t - Mod 'Xaero' (xaerominimap) 24.1 requires version 1.20.1 of 'Minecraft' (minecraft), but only the wrong version is present: 1.21.7!\n");
    check(d.kind == CrashKind::WrongMc && d.modId == "xaerominimap" && d.detail == "1.21.7", "yanlis Minecraft surumu");

    d = crash_analyze_text("\t - Mod 'Iris' (iris) 1.8.0 is incompatible with any version of mod 'OptiFabric' (optifabric), but a matching version is present: 1.14.3!\n");
    check(d.kind == CrashKind::Incompatible && d.modId == "iris" && d.depId == "optifabric", "uyumsuz modlar");

    d = crash_analyze_text("net.fabricmc.loader.impl.FormattedException: Mod ID `lithium` is present multiple times (Duplicate mod)\n");
    check(d.kind == CrashKind::Duplicate && d.modId == "lithium", "cift mod");

    // ---- JVM / bellek / Java ----
    d = crash_analyze_text("Exception in thread \"Render thread\" java.lang.OutOfMemoryError: Java heap space\n\tat x.y\n");
    check(d.kind == CrashKind::OutOfMemory && d.detail == "Java heap space", "bellek yetersiz");
    d = crash_analyze_text("Error occurred during initialization of VM\nCould not reserve enough space for 16777216KB object heap\n");
    check(d.kind == CrashKind::HeapTooBig, "Xmx fazla");
    d = crash_analyze_text("java.lang.UnsupportedClassVersionError: net/minecraft/client/main/Main has been compiled by a more recent version of the Java Runtime (class file version 65.0), this version of the Java Runtime only recognizes class file versions up to 52.0\n");
    check(d.kind == CrashKind::WrongJava && d.detail.rfind("65.0", 0) == 0, "yanlis Java");

    // ---- Mixin / mod çökmesi / GPU ----
    d = crash_analyze_text("org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: An unexpected critical error was encountered\n"
                           "Caused by: org.spongepowered.asm.mixin.throwables.MixinApplyError: Mixin [badmod.mixins.json:FooMixin from mod badmod] from phase [DEFAULT] in config [badmod.mixins.json] FAILED during APPLY\n");
    check(d.kind == CrashKind::MixinFail && d.modId == "badmod", "mixin hatasi");
    d = crash_analyze_text("Mixin apply for mod coolmod failed coolmod.mixins.json:BarMixin from mod coolmod -> net.minecraft.class_310\n");
    check(d.kind == CrashKind::MixinFail && d.modId == "coolmod", "mixin apply for mod");
    const std::string report =
        "---- Minecraft Crash Report ----\n// Uh... Did I do that?\n\nTime: 2026-12-11\nDescription: Rendering overlay\n\n"
        "java.lang.NullPointerException: Cannot invoke \"Object.hashCode()\"\n\tat net.minecraft.class_123.method(class_123.java)\n"
        "Mixins in Stacktrace:\n\tnet.minecraft.class_123:\n\t\tfancyhud.mixins.json:HudMixin (from mod fancyhud)\n"
        "\t\tfabric-rendering-v1.mixins.json:X (from mod fabric-rendering-v1)\n\t\tfancyhud.mixins.json:Hud2Mixin (from mod fancyhud)\n";
    d = crash_analyze_text(report);
    check(d.kind == CrashKind::ModCrash && d.modId == "fancyhud" && d.detail == "Rendering overlay" && d.suspects.size() == 2,
          "yigin izindeki mod (siklik sirasi)");
    d = crash_analyze_text("#  EXCEPTION_ACCESS_VIOLATION (0xc0000005) at pc=0x00007ffd, pid=1234\n# Problematic frame:\n# C  [atio6axx.dll+0x1a2b3c]\n");
    check(d.kind == CrashKind::GpuDriver && d.detail == "atio6axx.dll", "GPU surucusu");
    d = crash_analyze_text("[Render thread/INFO]: Stopping!\n");
    check(d.kind == CrashKind::Unknown, "imza yok -> Unknown");

    // ---- Kaynaklar: yalnızca bu çalışmaya ait rapor; jar eşleme; .disabled_by_ppl ----
    const fs::path root = fs::temp_directory_path() / ("ppl_crash_test_" + std::to_string(std::time(nullptr)));
    const fs::path game = root / "game", user = root / "mods";
    fs::create_directories(game / "crash-reports");
    fs::create_directories(game / "logs");
    fs::create_directories(user);
    const long long start = static_cast<long long>(std::time(nullptr));
    write_text(game / "crash-reports" / "crash-old-client.txt", "old");
    age(game / "crash-reports" / "crash-old-client.txt", 3600);
    check(crash_latest_report(game, start).empty(), "eski rapor bu calismaya sayilmaz");
    write_text(game / "crash-reports" / "crash-2026-12-11_19.00.00-client.txt", report);
    check(crash_latest_report(game, start) == "crash-2026-12-11_19.00.00-client.txt", "yeni rapor bulunur");
    write_text(game / "logs" / "latest.log", fabricMissing);
    write_text(root / "game_output.log", "onceki calisma: java.lang.OutOfMemoryError: Java heap space\nbu calisma\n");
    const long long offset = static_cast<long long>(std::string("onceki calisma: java.lang.OutOfMemoryError: Java heap space\n").size());
    auto src = crash_sources(game, start, root / "game_output.log", offset);
    check(src.size() == 3 && !src[0].reportFile.empty(), "kaynak sirasi: rapor, latest.log, game_output (offset)");
    check(src.size() == 3 && src[2].text == "bu calisma\n", "game_output.log yalnizca bu calismanin kismi");
    d = crash_analyze(src, 255);
    check(d.kind == CrashKind::ModCrash && d.show && d.exitCode == 255 && !d.reportFile.empty(), "ilk taninan kaynak kazanir");

    write_text(user / "fancyhud-1.0.jar", make_jar("fabric.mod.json", mod_json("fancyhud")));
    crash_resolve_jar(user, d);
    check(d.jar == "fancyhud-1.0.jar" && d.jarModId == "fancyhud", "sorunlu mod jar'i bulunur");
    std::string err;
    check(crash_disable_jar(user, d.jar, err) && fs::exists(user / ".disabled_by_ppl" / "fancyhud-1.0.jar") &&
              !fs::exists(user / "fancyhud-1.0.jar"),
          ".disabled_by_ppl klasorune tasinir");
    check(crash_disabled_jars(user).size() == 1, "devre disi liste");
    check(crash_restore_jar(user, "fancyhud-1.0.jar", err) && fs::exists(user / "fancyhud-1.0.jar"), "geri alinir");
    check(!crash_disable_jar(user, "../x.jar", err), "yol kacisi reddedilir");

    CrashDiag none = crash_analyze({}, 1);
    check(none.kind == CrashKind::Unknown && !none.show, "kaynak yok: pencere acilmaz (Gorev Yoneticisi kapatmasi)");
    CrashDiag rep = crash_analyze({{"Stopping!\n", "r.txt", "crash-x.txt"}}, -1);
    check(rep.kind == CrashKind::Unknown && rep.show, "taninmayan ama rapor var: pencere acilir");

    // ---- launcher.json: HUD alanları geçerlilik ----
    check(valid_zoom_key("C") && valid_zoom_key("F12") && valid_zoom_key("MOUSE4") && valid_zoom_key("LEFT_ALT"), "zoom tuslari");
    check(!valid_zoom_key("F13") && !valid_zoom_key("F01") && !valid_zoom_key("c") && !valid_zoom_key("ESC") && !valid_zoom_key(""),
          "gecersiz zoom tuslari");

    std::error_code ec;
    fs::remove_all(root, ec);
    std::printf("crashdoc: %s (%d hata)\n", g_fail ? "BASARISIZ" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}

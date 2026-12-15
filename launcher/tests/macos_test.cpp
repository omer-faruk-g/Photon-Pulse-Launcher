// macos_test.cpp — v7.0 macOS uyarlaması: yol kararları (veri, Minecraft, launcher.json), mimari seçimi (arm64 /
// x86_64 / Rosetta), Mojang kural adı ve yerel kütüphane süzgeci, Java çalışma zamanı platformu ve Adoptium yedeği,
// güncelleyicinin macOS'ta yalnızca bildirim yapması. Saf fonksiyonlar: Linux ve Windows'ta da çalışır.
#define STB_IMAGE_IMPLEMENTATION  // updater.cpp zip açıcısı stb_image'ın zlib çözücüsünü kullanır
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <map>
#include <string>

#include "gfx_profile.h"
#include "launch.h"
#include "platform.h"
#include "updater.h"
#include "versions.h"

using namespace hl;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("HATA %s:%d %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static std::map<std::string, std::string> g_env;
static std::string fake_env(const char* n) {
    auto it = g_env.find(n);
    return it == g_env.end() ? std::string() : it->second;
}

int main() {
    std::error_code ec;
    const fs::path base = fs::temp_directory_path() / "ppl_macos_test";
    fs::remove_all(base, ec);
    const fs::path app = base / "PhotonPulseLauncher.app" / "Contents" / "MacOS";
    fs::create_directories(app, ec);

#ifndef _WIN32  // "/Users/..." Windows'ta mutlak yol sayılmaz
    // Veri klasörü: ~/Library/Application Support/PhotonPulse/Launcher (boşluklu yol)
    g_env = {{"HOME", "/Users/ali veli"}, {"XDG_STATE_HOME", "/Users/ali veli/.st"}};
    const fs::path dd = data_dir_for(app, HostOs::MacOS, fake_env);
    CHECK(dd == P("/Users/ali veli") / "Library" / "Application Support" / "PhotonPulse" / "Launcher");
    CHECK(U(dd).find("Application Support") != std::string::npos);
    // Minecraft kökü resmi launcher ile aynı; PPL dosyaları <kök>/photonpulse
    CHECK(default_mc_dir_for(HostOs::MacOS, fake_env) == P("/Users/ali veli") / "Library" / "Application Support" / "minecraft");
    CHECK(default_mc_dir_for(HostOs::Linux, fake_env) == P("/Users/ali veli") / ".minecraft");
    // launcher.json: macOS'ta .app içine değil veri klasörüne; Windows/Linux'ta exe yanında (eski davranış)
    CHECK(config_dir_for(HostOs::MacOS, app, dd) == dd);
    CHECK(config_dir_for(HostOs::Linux, app, dd) == app);
    CHECK(config_dir_for(HostOs::Windows, app, dd) == app);
#endif
    g_env = {{"APPDATA", "C:/Users/x/AppData/Roaming"}};
    CHECK(default_mc_dir_for(HostOs::Windows, fake_env) == P("C:/Users/x/AppData/Roaming") / ".minecraft");
    g_env = {};
    CHECK(data_dir_for(app, HostOs::MacOS, fake_env) == app);  // HOME yoksa exe klasörü
    CHECK(default_mc_dir_for(HostOs::MacOS, fake_env).empty());
    g_env = {{"HOME", "goreli"}};
    CHECK(data_dir_for(app, HostOs::MacOS, fake_env) == app);  // göreli HOME kabul edilmez
    // Taşınabilir kurulum ve PPL_DATA_DIR macOS'ta da önce gelir
    write_text(app / "portable.txt", "");
    g_env = {{"HOME", "/Users/a"}};
    CHECK(data_dir_for(app, HostOs::MacOS, fake_env) == app / "ppl-veri");
    CHECK(config_dir_for(HostOs::MacOS, app, app / "ppl-veri") == app);
    fs::remove(app / "portable.txt", ec);
    g_env = {{"PPL_DATA_DIR", U(base / "ozel")}, {"HOME", "/Users/a"}};
    CHECK(data_dir_for(app, HostOs::MacOS, fake_env) == base / "ozel");

    // Mimari: arm64 dilimi her zaman arm64; x86_64 dilimi Rosetta altında arm64 (Apple Silicon'da arm64 Java seçilir)
    CHECK(host_arch_for(true, false, 0) == "arm64");
    CHECK(host_arch_for(false, true, 0) == "x86_64");
    CHECK(host_arch_for(false, true, 1) == "arm64");
    CHECK(host_arch_for(false, false, 0) == "other");
    const std::string ha = host_arch();
    CHECK(ha == "x86_64" || ha == "arm64" || ha == "other");

    // Mojang kural adı ve yerel kütüphane süzgeci
    CHECK(std::string(mojang_os_name(HostOs::MacOS)) == "osx");
    CHECK(std::string(mojang_os_name(HostOs::Windows)) == "windows");
    CHECK(std::string(mojang_os_name(HostOs::Linux)) == "linux");
    const std::string lw = "org.lwjgl:lwjgl:3.3.3:natives-macos", la = "org.lwjgl:lwjgl:3.3.3:natives-macos-arm64";
    CHECK(!native_lib_skipped(la, HostOs::MacOS, "arm64") && native_lib_skipped(lw, HostOs::MacOS, "arm64"));
    CHECK(native_lib_skipped(la, HostOs::MacOS, "x86_64") && !native_lib_skipped(lw, HostOs::MacOS, "x86_64"));
    CHECK(!native_lib_skipped("org.lwjgl:lwjgl:3.3.3", HostOs::MacOS, "arm64"));  // sınıf jar'ı her zaman
    CHECK(native_lib_skipped("org.lwjgl:lwjgl:3.3.3:natives-windows-arm64", HostOs::Windows, "x86_64"));
    CHECK(!native_lib_skipped("org.lwjgl:lwjgl:3.3.3:natives-windows", HostOs::Windows, "x86_64"));
    CHECK(!native_lib_skipped(lw, HostOs::Linux, "x86_64"));

    // Java çalışma zamanı: Mojang platform anahtarı ve Adoptium yedeği
    CHECK(std::string(mojang_runtime_platform(HostOs::MacOS, "arm64")) == "mac-os-arm64");
    CHECK(std::string(mojang_runtime_platform(HostOs::MacOS, "x86_64")) == "mac-os");
    CHECK(std::string(mojang_runtime_platform(HostOs::Windows, "x86_64")) == "windows-x64");
    CHECK(std::string(mojang_runtime_platform(HostOs::Linux, "x86_64")) == "linux");
    CHECK(adoptium_feature("java-runtime-delta") == 21 && adoptium_feature("java-runtime-gamma") == 17);
    CHECK(adoptium_feature("java-runtime-epsilon") == 25 && adoptium_feature("bilinmeyen") == 0);
    CHECK(adoptium_api_url(21, HostOs::MacOS, "arm64") ==
          "https://api.adoptium.net/v3/assets/latest/21/hotspot?architecture=aarch64&image_type=jre&os=mac&vendor=eclipse");
    CHECK(adoptium_api_url(21, HostOs::MacOS, "x86_64").find("architecture=x64&image_type=jre&os=mac") != std::string::npos);
    CHECK(adoptium_api_url(21, HostOs::Windows, "x86_64").empty());
    CHECK(adoptium_api_url(0, HostOs::MacOS, "arm64").empty());
    CHECK(adoptium_api_url(21, HostOs::MacOS, "other").empty());

    // Mojang mac runtime düzeni: jre.bundle/Contents/Home/bin/java (yalnızca macOS'ta aranır)
    if (is_macos()) {
        const fs::path mc = base / "mc";
        const fs::path j = mc / "runtime" / "java-runtime-delta" / mojang_runtime_platform(HostOs::MacOS, host_arch()) /
                           "java-runtime-delta" / "jre.bundle" / "Contents" / "Home" / "bin" / "java";
        write_text(j, "");
        CHECK(runtime_java(mc, "java-runtime-delta") == U(j));
    }

    // Güncelleyici: macOS yalnızca bildirir, indirme sayfası https ve macOS seçili
    CHECK(upd_notify_only("macos") && !upd_notify_only("windows") && !upd_notify_only("linux"));
    CHECK(std::string(kUpdDownloadPage).rfind("https://", 0) == 0);
    CHECK(std::string(kUpdDownloadPage).find("platform=macos") != std::string::npos);
    if (is_macos()) CHECK(upd_platform() == "macos");

    // macOS Güvenli profil: Apple GPU tümleşik sayılır, Ultra önerilmez, gerekçe OpenGL 4.1 sınırını söyler
    GfxProfileIn in;
    in.probeOk = true, in.device = "Apple M3 Max", in.cores = 16, in.ramMb = 64 * 1024, in.macos = true;
    GfxProfile p = gfx_profile_pick(in);
    CHECK(p.integrated && p.tier != GfxTier::Ultra);
    CHECK(p.reason.find("4.1") != std::string::npos && p.reason.find(';') == std::string::npos);
    in.device = "AMD Radeon Pro 5500M";
    p = gfx_profile_pick(in);
    CHECK(p.tier == GfxTier::High);  // Intel Mac ayrık GPU: Ultra yerine Yüksek
    for (const auto& kv : p.engine)
        if (kv.first == "framegen.enabled") CHECK(kv.second == "false");

    fs::remove_all(base, ec);
    std::printf(g_fail ? "macos_test: %d HATA\n" : "macos_test: tum testler gecti\n", g_fail);
    return g_fail ? 1 : 0;
}

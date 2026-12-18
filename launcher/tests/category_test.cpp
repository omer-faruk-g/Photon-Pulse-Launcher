// category_test.cpp — v4.0 kategoriler: göç, çalışma alanı <-> kategori, ekle/adlandır/sil/taşı, launcher.json
// gidiş-dönüşü, doğrulayıcılar ve HybridEngine jar eşitlemesi (ağ ve pencere yok).
#include <cstdio>
#include <string>

#include "engine_inst.h"
#include "launch.h"
#include "quickplay.h"
#include "sha256.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "ppl_category_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "mc" / "versions" / "sj", ec);

    // ---- doğrulayıcılar ----
    check(valid_category_name("PvP") && valid_category_name("Bed Wars 2") && valid_category_name("Şövalye"), "gecerli adlar");
    check(!valid_category_name("") && !valid_category_name(" a") && !valid_category_name("a ") &&
              !valid_category_name(std::string(25, 'x')) && !valid_category_name("a\nb"),
          "gecersiz adlar");
    check(valid_quick_cmd("/hub") && valid_quick_cmd("/warp pvp") && !valid_quick_cmd("hub") && !valid_quick_cmd("/") &&
              !valid_quick_cmd("/ hub") && !valid_quick_cmd("/a\nb"),
          "kisa komutlar");
    check(valid_server_addr("play.example.net") && valid_server_addr("mc.example.com:25566") && valid_server_addr("[::1]:25565") &&
              valid_server_addr("127.0.0.1"),
          "gecerli sunucu adresleri");
    check(!valid_server_addr("") && !valid_server_addr("a b") && !valid_server_addr("host:0") && !valid_server_addr("host:70000") &&
              !valid_server_addr("host:") && !valid_server_addr("::1") && !valid_server_addr("x;y"),
          "gecersiz sunucu adresleri");

    // ---- göç: v3 ayarları üç kategoriye ----
    Config c;
    c.mcDir = U(root / "mc");
    c.homeGameDir = c.gameDir = U(root / "mc" / "versions" / "sj");
    c.xmxMb = 6144, c.hudCps = true, c.selMc = "";
    category_migrate(c);
    check(c.categories.size() == 3 && c.categories[0].id == "pvp" && c.categories[0].legacy && !c.categories[1].legacy,
          "varsayilan kategoriler (PvP legacy)");
    check(c.activeCategory == "pvp" && c.categories[2].xmxMb == 6144 && c.categories[2].hudCps, "v3 ayarlari kopyalandi");
    check(category_apply(c, "pvp") && c.catLegacy && c.gameDir == c.homeGameDir && c.modsDir.empty(), "PvP kurulum klasorlerinde");

    // ---- geçiş: kaydedilmemiş çalışma değeri kategoride kalır ----
    c.xmxMb = 8192;  // sayfa değiştirdi (config_save çağrılmamış olabilir)
    check(category_apply(c, "survival"), "Survival'a gecis");
    check(!c.catLegacy && c.gameDir == U(category_root(c, "survival") / "game") && c.modsDir == U(category_root(c, "survival") / "mods"),
          "Survival kendi klasorlerinde");
    check(c.xmxMb == 6144 && category_find(c, "pvp")->xmxMb == 8192, "RAM kategoriye bagli");
    c.selMc = "1.21.4", c.analysis = true, c.quick = {{"H", "/hub"}};
    const LaunchTarget t = active_target(c);
    check(!t.home && t.gameDir == c.gameDir && t.versionId == "ppl-fabric-1.21.4", "legacy olmayan hedef kategori klasorunde");
    category_apply(c, "pvp");
    check(c.selMc.empty() && !c.analysis && c.quick.empty(), "PvP kendi degerlerine dondu");
    check(category_find(c, "survival")->selMc == "1.21.4" && category_find(c, "survival")->quick.size() == 1, "Survival degerleri saklandi");

    // ---- ekle / adlandır / taşı / sil ----
    const std::string id = category_add(c, "Bed Wars");
    check(!id.empty() && category_find(c, id) && category_find(c, id)->xmxMb == 8192 && !category_find(c, id)->legacy,
          "ekle: etkin kategoriden kopya, legacy degil");
    check(category_add(c, " kotu").empty(), "gecersiz adla eklenmez");
    check(category_rename(c, id, "BedWars") && category_find(c, id)->name == "BedWars", "yeniden adlandir");
    check(category_move(c, id, -1) && c.categories[2].id == id && !category_move(c, "pvp", -1), "tasi");
    category_apply(c, id);
    check(category_remove(c, id) && !category_find(c, id) && c.activeCategory == "pvp" && c.catLegacy, "etkin kategori silinince ilkine gecer");
    Config one = c;
    one.categories.resize(1);
    check(!category_remove(one, one.categories[0].id), "son kategori silinmez");

    // ---- launcher.json gidiş-dönüş ----
    category_apply(c, "survival");
    c.servers = {{"Lobi", "play.example.net:25566", "survival"}};
    const bool saved = config_save(c);
    Config r;
    std::string err;
    const bool loaded = config_load(r, err);
    check(saved && loaded, "launcher.json yaz/oku");
    check(r.categories.size() == 3 && r.activeCategory == "survival" && !r.catLegacy && r.selMc == "1.21.4" && r.analysis,
          "etkin kategori ve degerleri geri yuklendi");
    check(r.homeGameDir == c.homeGameDir && r.gameDir == c.gameDir, "kurulum klasoru ayri saklanir");
    check(r.quick.size() == 1 && r.quick[0].key == "H" && r.quick[0].cmd == "/hub", "kisa komutlar");
    check(r.servers.size() == 1 && r.servers[0].addr == "play.example.net:25566" && r.servers[0].category == "survival", "favori sunucular");
    fs::remove(config_path(), ec);

    // ---- oyun klasörü tohumlama ----
    write_text(root / "mc" / "versions" / "sj" / "options.txt", "fov:0.5\n");
    category_seed_game_dir(root / "mc" / "versions" / "sj", root / "g1");
    std::string opt;
    check(read_text(root / "g1" / "options.txt", opt) && opt == "fov:0.5\n", "options.txt kopyalandi");
    write_text(root / "g1" / "options.txt", "fov:1\n");
    category_seed_game_dir(root / "mc" / "versions" / "sj", root / "g1");
    check(read_text(root / "g1" / "options.txt", opt) && opt == "fov:1\n", "var olan options.txt korunur");

    // ---- HybridEngine jar eşitleme ----
    check(engine_full("1.21.4") && engine_full("1.21.8") && engine_full("26.4") && engine_full("1.21.11") && !engine_full("1.21.5") &&
              !engine_full("1.21.9"),
          "tam adaptorlu surumler");
    // v7.2: diğer her Fabric (1.14+) ve Legacy Fabric sürümü HybridEngine Lite
    check(engine_tier("1.21.5") == EngineTier::Lite && engine_tier("1.16.5") == EngineTier::Lite && engine_tier("1.14") == EngineTier::Lite &&
              engine_tier("26.1") == EngineTier::Lite && engine_tier("1.20.1-rc1") == EngineTier::Lite &&
              engine_tier("1.8.9") == EngineTier::Lite && engine_tier("1.12.2") == EngineTier::Lite && engine_tier("1.3.2") == EngineTier::Lite,
          "Lite surumleri");
    check(engine_tier("1.12.1") == EngineTier::None && engine_tier("1.2.5") == EngineTier::None && engine_tier("b1.7.3") == EngineTier::None &&
              engine_tier("25w14a") == EngineTier::None && engine_tier("") == EngineTier::None && !engine_supports("1.0"),
          "HybridEngine'siz surumler (Fabric/Legacy Fabric yok)");
    check(engine_java_component("1.16.5", "fabric", "jre-legacy") == "java-runtime-delta" &&
              engine_java_component("1.8.9", "fabric", "jre-legacy") == "java-runtime-delta" &&
              engine_java_component("1.18.2", "quilt", "java-runtime-gamma") == "java-runtime-delta" &&
              engine_java_component("1.16.5", "vanilla", "jre-legacy") == "jre-legacy" &&
              engine_java_component("1.12.1", "fabric", "jre-legacy") == "jre-legacy" &&
              engine_java_component("26.1", "fabric", "java-runtime-epsilon") == "java-runtime-epsilon" &&
              engine_java_component("1.21.5", "fabric", "java-runtime-delta") == "java-runtime-delta",
          "HybridEngine profili Java 21 (yukseltir, asla dusurmez)");
    check(engine_vulkan_default("26.4") && engine_vulkan_default("26.5") && !engine_vulkan_default("1.21.11"), "Vulkan varsayilan surumler");
    Config e = c;
    e.catLegacy = false;
    const fs::path mods = root / "mods";
    EngineSync s0 = engine_sync(e, mods);
    check(!s0.installed && !s0.err.empty(), "jar yoksa hata, kurulum yok");
    write_text(engine_dir(e) / "hybridengine-4.0.0.jar", "jar-v4");
    write_text(mods / "hybridengine-3.6.0.jar", "eski");
    write_text(mods / "sodium.jar", "s");
    EngineSync s1 = engine_sync(e, mods);
    std::string j;
    check(s1.installed && s1.copied && read_text(mods / "hybridengine-4.0.0.jar", j) && j == "jar-v4", "jar kopyalandi");
    check(!fs::exists(mods / "hybridengine-3.6.0.jar") && fs::exists(mods / "sodium.jar"), "eski kopya silindi, diger modlar kaldi");
    check(s1.sha256 == sha256_file(mods / "hybridengine-4.0.0.jar") && s1.sha256.size() == 64, "sha256 onay icin dondu");
    EngineSync s2 = engine_sync(e, mods);
    check(s2.installed && !s2.copied, "ayni jar yeniden kopyalanmaz");
    e.catLegacy = true;
    check(!engine_sync(e, mods).installed, "legacy kategoride dokunulmaz (modpack kilidi)");
    const fs::path pmods = root / "versions" / "ppl-fabric-1.8.9" / "mods";
    EngineSync sp = engine_sync(e, pmods, true);
    check(sp.installed && sp.copied && fs::exists(pmods / "hybridengine-4.0.0.jar"), "legacy kategoride surum profiline kurulur (v7.2)");

    // ---- ortak görünüm dosyaları ----
    write_text(root / "home" / "hybridengine" / "skin.png", "png");
    write_text(root / "cat" / "hybridengine" / "look.properties", "eski");
    engine_share_look(root / "home", root / "cat");
    check(read_text(root / "cat" / "hybridengine" / "skin.png", j) && j == "png", "skin kategoriye kopyalandi");
    check(!fs::exists(root / "cat" / "hybridengine" / "look.properties"), "kurulumda olmayan dosya kategoriden kalkti");

    // ---- hızlı giriş ve kısa komutlar ----
    check(normalize_server_addr("  Play.Example.NET:25565 ") == "play.example.net:25565" && normalize_server_addr("a b").empty(),
          "adres normallestirme");
    auto props = quick_props({{"H", "/hub"}, {"", "/spawn"}, {"F13", "/x"}, {"J", "lobby"}, {"MOUSE4", "/warp pvp"}}, true);
    auto get = [&](const std::string& k) {
        for (const auto& [key, v] : props)
            if (key == k) return v;
        return std::string("?");
    };
    check(get("quick.count") == "2" && get("quick.1.key") == "H" && get("quick.2.cmd") == "/warp pvp" && get("quick.3.key") == "?",
          "yalnizca gecerli ve tusu olan komutlar");
    check(get("analysis.enabled") == "true" && quick_props({}, false)[0].second == "0", "analiz anahtari ve bos liste");

    fs::remove_all(root, ec);
    std::printf("category: %s (%d hata)\n", g_fail ? "BASARISIZ" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}

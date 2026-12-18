// versions_test.cpp — v7.2 tüm Minecraft sürümleri: Mojang listesi, süzgeç, Fabric/saf yükleyici kararı, eski yerel
// kütüphaneler (natives) ve sanal asset klasörü, eski bir sürümün (1.8.9 benzeri) başlatma komutu. Ağ yok.
#define STB_IMAGE_IMPLEMENTATION  // natives.cpp zip açıcısı stb_image'ın zlib çözücüsünü kullanır
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "json.h"
#include "launch.h"
#include "natives.h"
#include "versions.h"

using namespace hl;

static int fails = 0;
static void check(bool ok, const char* what) {
    if (!ok) ++fails, std::printf("FAIL: %s\n", what);
}

static Json parse(const std::string& s) {
    Json j;
    std::string e;
    if (!json_parse(s, j, &e)) std::printf("JSON: %s\n", e.c_str());
    return j;
}

// Tek girdili sıkıştırmasız (stored) zip; CRC denetlenmez (açıcı da denetlemez).
static void put16(std::string& o, unsigned v) { o += char(v & 255), o += char(v >> 8 & 255); }
static void put32(std::string& o, unsigned v) { put16(o, v & 0xffff), put16(o, v >> 16); }
static std::string stored_zip(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string out, cd;
    for (const auto& [name, body] : files) {
        const unsigned off = static_cast<unsigned>(out.size());
        put32(out, 0x04034b50), put16(out, 20), put16(out, 0), put16(out, 0), put32(out, 0), put32(out, 0);
        put32(out, static_cast<unsigned>(body.size())), put32(out, static_cast<unsigned>(body.size()));
        put16(out, static_cast<unsigned>(name.size())), put16(out, 0);
        out += name + body;
        put32(cd, 0x02014b50), put16(cd, 20), put16(cd, 20), put16(cd, 0), put16(cd, 0), put32(cd, 0), put32(cd, 0);
        put32(cd, static_cast<unsigned>(body.size())), put32(cd, static_cast<unsigned>(body.size()));
        put16(cd, static_cast<unsigned>(name.size())), put16(cd, 0), put16(cd, 0), put16(cd, 0), put16(cd, 0);
        put32(cd, 0), put32(cd, off);
        cd += name;
    }
    const unsigned cdOff = static_cast<unsigned>(out.size());
    out += cd;
    put32(out, 0x06054b50), put16(out, 0), put16(out, 0), put16(out, static_cast<unsigned>(files.size()));
    put16(out, static_cast<unsigned>(files.size())), put32(out, static_cast<unsigned>(cd.size())), put32(out, cdOff), put16(out, 0);
    return out;
}

static bool has(const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); }
static bool has_prefix(const std::vector<std::string>& v, const std::string& p) {
    return std::any_of(v.begin(), v.end(), [&](const std::string& s) { return s.rfind(p, 0) == 0; });
}

int main() {
    // ---- Mojang listesi: tüm türler, kurulum profili hariç, sıra korunur (en yeniden eskiye) ----
    const Json man = parse(R"({"versions":[
        {"id":"26.5-snapshot-1","type":"snapshot","url":"u0","sha1":"s0"},
        {"id":"26.4","type":"release","url":"u1","sha1":"s1"},
        {"id":"1.21.7","type":"release","url":"u2","sha1":"s2"},
        {"id":"1.20.1","type":"release","url":"u3","sha1":"s3"},
        {"id":"1.8.9","type":"release","url":"u4","sha1":"s4"},
        {"id":"b1.7.3","type":"old_beta","url":"u5","sha1":"s5"},
        {"id":"rd-132211","type":"old_alpha","url":"u6","sha1":"s6"}]})");
    std::vector<McVersion> all;
    versions_from_manifest(man, all);
    check(all.size() == 6, "1.21.7 (kurulum profili) dışında hepsi listede");
    check(all.front().id == "26.5-snapshot-1" && all.back().id == "rd-132211" && all.back().type == "old_alpha", "tür ve sıra");
    auto ids = [](const std::vector<const McVersion*>& v) {
        std::string s;
        for (auto* x : v) s += x->id + ",";
        return s;
    };
    check(ids(versions_filter(all, false, false, "", false)) == "26.4,1.20.1,1.8.9,", "varsayılan: yalnız kararlılar");
    check(ids(versions_filter(all, false, true, "", true)) == "rd-132211,b1.7.3,1.8.9,1.20.1,26.4,", "eskiden yeniye + beta/alfa");
    check(ids(versions_filter(all, true, true, "SNAP", false)) == "26.5-snapshot-1,", "arama büyük/küçük harf duyarsız");
    check(ids(versions_filter(all, false, false, " 1.8 ", false)) == "1.8.9,", "arama boşlukları yok sayar");

    // ---- Fabric mümkün mü / yükleyici ----
    check(fabric_possible("1.14", "release") && fabric_possible("1.20.1", "release") && fabric_possible("26.4", "release"), "Fabric 1.14+");
    // v7.2: 1.14 öncesinde Legacy Fabric sürümleri
    check(fabric_possible("1.12.2", "release") && fabric_possible("1.8.9", "release") && fabric_possible("1.3.2", "release") &&
              !fabric_possible("1.12.1", "release") && !fabric_possible("1.2.5", "release") && !fabric_possible("1.0", "release"),
          "1.14 öncesi: yalnızca Legacy Fabric sürümleri");
    check(!quilt_possible("1.8.9", "release") && quilt_possible("1.14", "release") && quilt_possible("1.21.5", "release"), "Quilt 1.14+");
    check(loader_meta_url("fabric", "1.8.9") == "https://meta.legacyfabric.net/v2/versions/loader/" &&
              loader_meta_url("fabric", "1.16.5") == "https://meta.fabricmc.net/v2/versions/loader/" &&
              loader_meta_url("quilt", "1.20.1") == "https://meta.quiltmc.org/v3/versions/loader/" &&
              loader_default_maven("fabric", "1.12.2") == "https://maven.legacyfabric.net/" &&
              loader_default_maven("fabric", "1.21.5") == "https://maven.fabricmc.net/",
          "Legacy Fabric meta ve Maven adresleri");
    check(modrinth_loaders("fabric", "1.8.9") == "[\"legacy-fabric\"]" && modrinth_loaders("fabric", "1.20.1") == "[\"fabric\"]" &&
              modrinth_loaders("quilt", "1.20.1") == "[\"quilt\",\"fabric\"]",
          "Modrinth yukleyici filtresi");
    check(!fabric_possible("b1.7.3", "old_beta") && !fabric_possible("rd-132211", "old_alpha"), "beta/alfa Fabric yok");
    check(normalize_loader("vanilla") == "vanilla" && normalize_loader("quilt") == "quilt" && normalize_loader("forge") == "forge" && normalize_loader("neoforge") == "neoforge" && normalize_loader("banana") == "fabric",
          "yükleyici normalleştirme");
    check(profile_id("vanilla", "1.8.9") == "ppl-vanilla-1.8.9" && profile_id("fabric", "1.20.1") == "ppl-fabric-1.20.1" &&
              profile_id("x", "1.20.1") == "ppl-fabric-1.20.1",
          "profil kimliği");
    check(adoptium_feature("jre-legacy") == 8, "Java 8 (jre-legacy) Adoptium yedeği");

    // ---- Eski yerel kütüphane sınıflandırıcısı ----
    const Json lwjglPlat = parse(R"({"name":"org.lwjgl.lwjgl:lwjgl-platform:2.9.4-nightly-20150209",
        "natives":{"linux":"natives-linux","osx":"natives-osx","windows":"natives-windows-${arch}"},
        "extract":{"exclude":["META-INF/"]}})");
    check(native_classifier(lwjglPlat, HostOs::Windows) == "natives-windows-64", "${arch} -> 64");
    check(native_classifier(lwjglPlat, HostOs::Linux) == "natives-linux", "linux sınıflandırıcısı");
    check(native_classifier(parse(R"({"name":"a:b:1"})"), HostOs::Linux).empty(), "natives yoksa boş");
    check(natives_entry_wanted("liblwjgl64.so", {}) && !natives_entry_wanted("META-INF/MANIFEST.MF", {}) &&
              !natives_entry_wanted("dir/", {}) && !natives_entry_wanted("x/skip.txt", {"x/"}) &&
              !natives_entry_wanted("../evil.so", {}),
          "natives girdi süzgeci");
    check(assets_virtual(parse(R"({"virtual":true})")) && assets_virtual(parse(R"({"map_to_resources":true})")) &&
              !assets_virtual(parse(R"({"objects":{}})")),
          "sanal asset dizini");

    // ---- Uçtan uca (dosya sistemi): 1.8.9 benzeri eski sürüm, saf profil, natives açma, başlatma komutu ----
    const fs::path mc = fs::temp_directory_path() / "ppl_versions_test";
    std::error_code ec;
    fs::remove_all(mc, ec);
    const std::string osKey = mojang_os_name(host_os());
    const std::string natCls = osKey == "windows" ? "natives-windows-64" : osKey == "osx" ? "natives-osx" : "natives-linux";
    const std::string natRel = "org/lwjgl/lwjgl/lwjgl-platform/2.9.4/lwjgl-platform-2.9.4-" + natCls + ".jar";
    const std::string vjText = R"({"id":"1.8.9","type":"release","mainClass":"net.minecraft.client.main.Main",
        "minecraftArguments":"--username ${auth_player_name} --version ${version_name} --gameDir ${game_directory} --assetsDir ${game_assets} --assetIndex ${assets_index_name}",
        "assetIndex":{"id":"legacy","url":"x","sha1":"x"},"assets":"legacy",
        "javaVersion":{"component":"jre-legacy","majorVersion":8},
        "libraries":[
          {"name":"org.lwjgl.lwjgl:lwjgl:2.9.4","downloads":{"artifact":{"path":"org/lwjgl/lwjgl/lwjgl/2.9.4/lwjgl-2.9.4.jar","url":"x","sha1":"x","size":1}}},
          {"name":"org.lwjgl.lwjgl:lwjgl-platform:2.9.4","natives":{"linux":"natives-linux","osx":"natives-osx","windows":"natives-windows-${arch}"},
           "extract":{"exclude":["META-INF/"]},
           "downloads":{"classifiers":{")" + natCls + R"(":{"path":")" + natRel + R"(","url":"x","sha1":"x","size":1}}}}]})";
    write_text(mc / "versions" / "1.8.9" / "1.8.9.json", vjText);
    write_text(mc / "versions" / "1.8.9" / "1.8.9.jar", "jar");
    write_text(mc / "libraries" / "org/lwjgl/lwjgl/lwjgl/2.9.4/lwjgl-2.9.4.jar", "x");
    write_text(mc / "libraries" / P(natRel),
               stored_zip({{"liblwjgl64.so", "ELF-ish"}, {"lwjgl64.dll", "MZ"}, {"META-INF/MANIFEST.MF", "m"}}));
    write_text(mc / "assets" / "indexes" / "legacy.json", R"({"virtual":true,"objects":{}})");
    write_text(mc / "versions" / "ppl-vanilla-1.8.9" / "ppl-vanilla-1.8.9.json",
               R"({"id":"ppl-vanilla-1.8.9","inheritsFrom":"1.8.9","type":"release"})");

    int n = 0;
    std::string err;
    check(natives_extract(mc, "1.8.9", "ppl-vanilla-1.8.9", n, err), ("natives_extract: " + err).c_str());
    check(n == 2, "iki yerel dosya açıldı");
    const fs::path natDir = mc / "versions" / "ppl-vanilla-1.8.9" / "natives";
    std::string body;
    check(read_text(natDir / "liblwjgl64.so", body) && body == "ELF-ish", "açılan dosya içeriği");
    check(!fs::exists(natDir / "META-INF" / "MANIFEST.MF", ec), "META-INF atlandı");
    check(natives_extract(mc, "1.8.9", "ppl-vanilla-1.8.9", n, err) && n == 0, "ikinci çağrı dosya yazmaz");

    Config c;
    c.mcDir = U(mc);
    c.selMc = "1.8.9";
    c.selLoader = "vanilla";
    c.catLegacy = false;
    c.gameDir = U(mc / "photonpulse" / "categories" / "eski" / "game");
    const LaunchTarget t = active_target(c);
    check(t.versionId == "ppl-vanilla-1.8.9" && !t.home, "saf profil hedefi");
    std::vector<std::string> argv;
    std::string warn;
    err.clear();
    check(build_command(c, t, offline_auth("Tester"), argv, err, warn), ("build_command: " + err).c_str());
    check(has(argv, "-Djava.library.path=" + U(natDir)), "java.library.path profilin natives klasörü");
    check(has(argv, U(mc / "assets" / "virtual" / "legacy")), "--assetsDir sanal klasör");
    check(has(argv, "net.minecraft.client.main.Main") && has(argv, "legacy"), "ana sınıf ve asset dizini adı");
    const auto cp = std::find(argv.begin(), argv.end(), "-cp");
    check(cp != argv.end() && cp + 1 != argv.end() && cp[1].find("lwjgl-platform") == std::string::npos &&
              cp[1].find("lwjgl-2.9.4.jar") != std::string::npos && cp[1].find("1.8.9.jar") != std::string::npos,
          "yalnız-natives kütüphane sınıf yolunda değil");
    check(warn.find("lwjgl-platform") == std::string::npos, "eksik kütüphane uyarısı yok");
    check(!has(argv, "-XstartOnFirstThread"), "LWJGL 2: -XstartOnFirstThread yok");
    check(uses_lwjgl2(parse(vjText)) && !uses_lwjgl2(parse(R"({"libraries":[{"name":"org.lwjgl:lwjgl:3.3.3"}]})")), "LWJGL 2 tespiti");
    check(!has_prefix(argv, "-XX:+UseZGC"), "Java 8: ZGC yok");
    fs::remove_all(mc, ec);

    std::printf(fails ? "versions_test: %d FAIL\n" : "versions_test: OK\n", fails);
    return fails ? 1 : 0;
}

// mrpack_test.cpp — v4.0 ".mrpack Dışa Aktar": zip yazıcı (CRC, merkezi dizin), sürüm profili okuma,
// modrinth.index.json, Modrinth eşleşmesi (sahte ağ) ve overrides/ içeriği. Ağ ve pencere yok.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>

#include "json.h"
#include "mrpack.h"
#include "sha512.h"
#include "versions.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static void put(const fs::path& p, const std::string& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary) << s;
}

static std::uint32_t rd32(const std::string& s, std::size_t o) {
    return std::uint32_t(std::uint8_t(s[o])) | std::uint32_t(std::uint8_t(s[o + 1])) << 8 |
           std::uint32_t(std::uint8_t(s[o + 2])) << 16 | std::uint32_t(std::uint8_t(s[o + 3])) << 24;
}
static unsigned rd16(const std::string& s, std::size_t o) { return unsigned(std::uint8_t(s[o])) | unsigned(std::uint8_t(s[o + 1])) << 8; }

// Zip'i merkezi dizinden okur: ad -> içerik (CRC doğrulanır).
static bool unzip(const fs::path& p, std::map<std::string, std::string>& out) {
    std::ifstream f(p, std::ios::binary);
    const std::string z((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (z.size() < 22 || rd32(z, z.size() - 22) != 0x06054b50) return false;
    const std::size_t n = rd16(z, z.size() - 12);
    std::size_t cd = rd32(z, z.size() - 6);
    for (std::size_t i = 0; i < n; ++i) {
        if (rd32(z, cd) != 0x02014b50) return false;
        const std::uint32_t crc = rd32(z, cd + 16), size = rd32(z, cd + 20), off = rd32(z, cd + 42);
        const unsigned nl = rd16(z, cd + 28);
        const std::string name = z.substr(cd + 46, nl);
        if (rd32(z, off) != 0x04034b50 || rd16(z, off + 8) != 0) return false;
        const std::string data = z.substr(off + 30 + rd16(z, off + 26), size);
        if (crc32_update(0, data.data(), data.size()) != crc) return false;
        out[name] = data;
        cd += 46 + nl + rd16(z, cd + 30) + rd16(z, cd + 32);
    }
    return true;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "ppl_mrpack_test";
    std::error_code ec;
    fs::remove_all(root, ec);

    check(crc32_update(0, "123456789", 9) == 0xCBF43926u, "crc32 bilinen deger");
    check(mrpack_safe_name("Bed Wars 2") == "Bed-Wars-2" && mrpack_safe_name("Şş") == "kategori", "guvenli dosya adi");

    // ---- zip gidiş-dönüşü ----
    put(root / "a.bin", std::string("\x00\x01jar", 5));
    std::string zerr;
    check(zip_write(root / "t.zip", {{"x/a.bin", root / "a.bin", {}}, {"çay.txt", {}, "merhaba"}}, zerr), "zip yazildi");
    std::map<std::string, std::string> z;
    check(unzip(root / "t.zip", z) && z["x/a.bin"] == std::string("\x00\x01jar", 5) && z["çay.txt"] == "merhaba",
          "zip okundu (CRC + UTF-8 ad)");

    // ---- sürüm profili ----
    Config c;
    c.mcDir = U(root / "mc");
    c.selMc = "1.21.4", c.selLoader = "fabric", c.catLegacy = false;
    c.gameDir = U(root / "mc" / "photonpulse" / "categories" / "survival" / "game");
    const std::string id = profile_id("fabric", "1.21.4");
    PackVersion v;
    std::string err;
    check(!pack_version_info(root / "mc", id, v, err) && !err.empty(), "kurulmamis surum: hata");
    put(root / "mc" / "versions" / id / (id + ".json"),
        "{\"id\":\"" + id + "\",\"inheritsFrom\":\"1.21.4\",\"libraries\":[{\"name\":\"org.ow2.asm:asm:9.7\"},"
        "{\"name\":\"net.fabricmc:fabric-loader:0.16.10\"}]}");
    check(pack_version_info(root / "mc", id, v, err) && v.mc == "1.21.4" && v.loaderKey == "fabric-loader" &&
              v.loaderVer == "0.16.10",
          "surum profili: minecraft + fabric-loader");
    // TLauncher kurulum profili ("sj"): inheritsFrom yok, kimlik Minecraft sürümü değil.
    put(root / "mc" / "versions" / "sj" / "sj.json",
        "{\"id\":\"sj\",\"libraries\":[{\"name\":\"net.fabricmc:intermediary:1.21.7\"},"
        "{\"name\":\"net.fabricmc:fabric-loader:0.19.3\"}]}");
    check(pack_version_info(root / "mc", "sj", v, err) && v.mc == "1.21.7" && v.loaderVer == "0.19.3",
          "duzlestirilmis profil: minecraft surumu intermediary'den");

    // ---- dışa aktarma: biri Modrinth'te, biri değil ----
    const fs::path game = P(c.gameDir), userDir = root / "mc" / "photonpulse" / "categories" / "survival" / "mods";
    put(game / "mods" / "sodium.jar", "sodium-icerik");
    put(userDir / "hybridengine-4.0.0.jar", "motor-icerik");
    put(userDir / "sodium-kopya.jar", "sodium-icerik");  // aynı SHA-512: bir kez
    put(userDir / ".hold" / "bekleyen.jar", "x");       // alt klasör: alınmaz
    put(game / "config" / "sodium-options.json", "{}");
    put(game / "options.txt", "fov:0.5");
    put(game / "hybridengine" / "hybridengine.properties", "hud.fps=true");
    put(game / "hybridengine" / "bench" / "1.json", "{}");
    put(game / "saves" / "dunya" / "level.dat", "x");  // dünyalar pakete girmez
    std::string s256, sodium512;
    hash_file_256_512(game / "mods" / "sodium.jar", s256, sodium512);
    std::string asked;
    const PackPost post = [&](const std::string& url, const std::string& body, std::string& resp) {
        asked = body;
        if (url != "https://api.modrinth.com/v2/version_files") return false;
        resp = "{\"" + sodium512 + "\":{\"files\":[{\"url\":\"https://cdn.modrinth.com/data/AANobbMI/sodium.jar\","
               "\"size\":13,\"hashes\":{\"sha1\":\"" + std::string(40, 'a') + "\",\"sha512\":\"" + sodium512 + "\"}}]}}";
        return true;
    };
    Job j;
    PackResult r;
    check(mrpack_export(c, userDir, post, j, r), "mrpack_export");
    if (!r.err.empty()) std::printf("     hata: %s\n", r.err.c_str());
    check(r.remote == 1 && r.local == 1 && r.overrides == 3, "1 Modrinth + 1 gomulu jar + 3 ayar dosyasi");
    z.clear();
    check(unzip(r.out, z), "paket okunabilir zip");
    check(z.count("overrides/mods/hybridengine-4.0.0.jar") && z.count("overrides/config/sodium-options.json") &&
              z.count("overrides/options.txt") && z.count("overrides/hybridengine/hybridengine.properties"),
          "overrides icerigi");
    check(!z.count("overrides/mods/sodium.jar") && !z.count("overrides/mods/sodium-kopya.jar") &&
              !z.count("overrides/saves/dunya/level.dat") && !z.count("overrides/hybridengine/bench/1.json"),
          "Modrinth jar'i, dunyalar ve bench dosyalari gomulmedi");
    Json idx;
    check(json_parse(z["modrinth.index.json"], idx) && idx["formatVersion"].num() == 1 && idx["game"].str() == "minecraft" &&
              idx["dependencies"]["minecraft"].str() == "1.21.4" && idx["dependencies"]["fabric-loader"].str() == "0.16.10",
          "index: bicim + bagimliliklar");
    check(idx["files"].a.size() == 1 && idx["files"][std::size_t(0)]["path"].str() == "mods/sodium.jar" &&
              idx["files"][std::size_t(0)]["hashes"]["sha512"].str() == sodium512 && idx["files"][std::size_t(0)]["fileSize"].num() == 13 &&
              idx["files"][std::size_t(0)]["downloads"][std::size_t(0)].str().rfind("https://cdn.modrinth.com/", 0) == 0,
          "index: Modrinth dosyasi");

    // Modrinth'e ulaşılamazsa her jar gömülür; güvenilmeyen adres reddedilir.
    PackFile pf;
    check(!mrpack_parse_known("{\"" + sodium512 + "\":{\"files\":[{\"url\":\"https://evil.example/s.jar\",\"size\":1,"
                              "\"hashes\":{\"sha1\":\"" + std::string(40, 'a') + "\",\"sha512\":\"" + sodium512 + "\"}}]}}",
                              "mods/s.jar", sodium512, pf),
          "cdn.modrinth.com disi adres reddedildi");
    fs::remove(r.out, ec);
    PackResult r2;
    check(mrpack_export(c, userDir, [](const std::string&, const std::string&, std::string&) { return false; }, j, r2) &&
              r2.remote == 0 && r2.local == 2,
          "cevrimdisi: tum jar'lar gomuldu");

    fs::remove_all(root, ec);
    std::printf(g_fail ? "%d hata\n" : "Tum testler gecti\n", g_fail);
    return g_fail ? 1 : 0;
}

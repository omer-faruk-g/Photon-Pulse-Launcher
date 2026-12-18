// import_test.cpp — v7.4 modpack içe aktarma + Forge/NeoForge seçicileri (ağ yok, sahte indirme).
// .mrpack (özet doğrulama, env.client, overrides + client-overrides, güvensiz yollar), CurseForge manifesti
// (yükleyici, CF dosyalarının içerikten türü), Prism instance'ı, resmi launcher profilleri, instance taşıma.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <fstream>
#include <map>

#include "json.h"
#include "loader_forge.h"
#include "modpack_import.h"
#include "mrpack.h"
#include "packstore.h"
#include "sha256.h"
#include "sha512.h"
#include "zipread.h"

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
static std::string get(const fs::path& p) {
    std::string s;
    read_text(p, s);
    return s;
}
static std::string sha1_of(const std::string& s) {
    Sha1 h;
    h.update(s.data(), s.size());
    return h.hex();
}
static std::string sha512_of(const fs::path& p) {
    std::string a, b;
    hash_file_256_512(p, a, b);
    return b;
}
static std::string env_none(const char*) { return ""; }

int main() {
    const fs::path root = fs::temp_directory_path() / "ppl_import_test";
    std::error_code ec;
    fs::remove_all(root, ec);

    // ---- yardımcılar ----
    check(zip_safe_name("config/a.json") && !zip_safe_name("../x") && !zip_safe_name("/etc/x") && !zip_safe_name("a/../b") &&
              !zip_safe_name("C:/x") && !zip_safe_name("a\\b") && !zip_safe_name(""),
          "zip_safe_name: göreli yol kabul, ../ / mutlak / sürücü reddedilir");
    check(neoforge_mc_of("21.1.77") == "1.21.1" && neoforge_mc_of("20.4.237") == "1.20.4" && neoforge_mc_of("21.0.10-beta") == "1.21" &&
              neoforge_mc_of("26.1.0.5") == "26.1" && neoforge_mc_of("26.1.2.3") == "26.1.2",
          "NeoForge sürümünden Minecraft sürümü");
    std::string mc, ld, v;
    import_parse_version_id("fabric-loader-0.16.10-1.21.4", mc, ld, v);
    check(mc == "1.21.4" && ld == "fabric" && v == "0.16.10", "resmi kimlik: fabric-loader");
    import_parse_version_id("1.20.1-forge-47.2.0", mc, ld, v);
    check(mc == "1.20.1" && ld == "forge" && v == "47.2.0", "resmi kimlik: forge");
    import_parse_version_id("neoforge-21.1.77", mc, ld, v);
    check(mc == "1.21.1" && ld == "neoforge" && v == "21.1.77", "resmi kimlik: neoforge");
    import_parse_version_id("1.21.4", mc, ld, v);
    check(mc == "1.21.4" && ld == "vanilla", "resmi kimlik: saf");
    check(import_mrpack_url_ok("https://cdn.modrinth.com/data/a/b.jar") && import_mrpack_url_ok("https://github.com/x/y") &&
              !import_mrpack_url_ok("http://cdn.modrinth.com/a") && !import_mrpack_url_ok("https://evil.com/a.jar") &&
              !import_mrpack_url_ok("https://cdn.modrinth.com@evil.com/a"),
          "mrpack adres kuralı (https + izinli alanlar)");

    // ---- Forge / NeoForge seçicileri ----
    check(neoforge_prefix("1.21.1") == "21.1." && neoforge_prefix("1.21") == "21.0." && neoforge_prefix("26.1") == "26.1.0.",
          "NeoForge sürüm öneki");
    const std::string nf = R"({"isSnapshot":false,"versions":["21.1.1","21.1.77","21.1.9","21.10.2","21.1.80-beta","21.2.0-beta"]})";
    check(neoforge_pick(nf, "1.21.1") == "21.1.77", "NeoForge: en yeni kararlı (21.1.77 > 21.1.9, 21.10.x başka sürüm)");
    check(neoforge_pick(nf, "1.21.2") == "21.2.0-beta", "NeoForge: kararlı yoksa beta");
    check(neoforge_pick(nf, "1.20.6").empty(), "NeoForge: uyumlu sürüm yok");
    const std::string fp = R"({"promos":{"1.20.1-latest":"47.4.0","1.20.1-recommended":"47.3.0","1.21.4-latest":"54.1.0"}})";
    check(forge_pick(fp, "1.20.1") == "47.3.0" && forge_pick(fp, "1.21.4") == "54.1.0" && forge_pick(fp, "1.8").empty(),
          "Forge: recommended, yoksa latest");
    check(forge_installer_url("forge", "1.20.1", "47.3.0") ==
                  "https://maven.minecraftforge.net/net/minecraftforge/forge/1.20.1-47.3.0/forge-1.20.1-47.3.0-installer.jar" &&
              forge_installer_url("neoforge", "1.21.1", "21.1.77") ==
                  "https://maven.neoforged.net/releases/net/neoforged/neoforge/21.1.77/neoforge-21.1.77-installer.jar",
          "kurucu adresleri");
    check(forge_profile_id(R"({"version":"neoforge-21.1.77"})") == "neoforge-21.1.77" &&
              forge_profile_id(R"({"install":{"target":"1.12.2-forge-14.23.5.2860"}})") == "1.12.2-forge-14.23.5.2860" &&
              forge_profile_id(R"({"version":"../x"})").empty(),
          "install_profile.json profil kimliği (+ yol aşımı reddi)");
    check(forge_possible("1.20.1", "release") && !forge_possible("1.7.10", "release") && neoforge_possible("1.21.1", "release") &&
              !neoforge_possible("1.20.1", "release") && neoforge_possible("26.1", "release") && !neoforge_possible("1.21.5", "snapshot"),
          "Forge 1.12.2+, NeoForge 1.20.2+");
    check(normalize_loader("neoforge") == "neoforge" && normalize_loader("forge") == "forge" && profile_id("neoforge", "1.21.1") == "ppl-neoforge-1.21.1" &&
              modrinth_loaders("neoforge", "1.21.1") == "[\"neoforge\"]",
          "yükleyici adı, profil kimliği, Modrinth süzgeci");

    // ---- .mrpack ----
    const std::string jarA = "PK-mod-a", jarB = "PK-mod-b", rp = "resource-pack";
    std::map<std::string, std::string> remote = {{"https://cdn.modrinth.com/data/a/a.jar", jarA},
                                                 {"https://cdn.modrinth.com/data/b/b.jar", jarB},
                                                 {"https://cdn.modrinth.com/data/r/r.zip", rp}};
    auto fileJson = [&](const std::string& path, const std::string& url, const std::string& data, const std::string& client) {
        put(root / "tmp" / "h", data);
        return "{\"path\":\"" + path + "\",\"hashes\":{\"sha1\":\"" + sha1_of(data) + "\",\"sha512\":\"" + sha512_of(root / "tmp" / "h") +
               "\"},\"env\":{\"client\":\"" + client + "\",\"server\":\"required\"},\"downloads\":[\"" + url + "\"],\"fileSize\":" +
               std::to_string(data.size()) + "}";
    };
    const std::string index = std::string("{\"formatVersion\":1,\"game\":\"minecraft\",\"versionId\":\"2.0\",\"name\":\"Test Paketi\",") +
                              "\"dependencies\":{\"minecraft\":\"1.21.1\",\"neoforge\":\"21.1.77\"},\"files\":[" +
                              fileJson("mods/a.jar", "https://cdn.modrinth.com/data/a/a.jar", jarA, "required") + "," +
                              fileJson("mods/b.jar", "https://cdn.modrinth.com/data/b/b.jar", jarB, "optional") + "," +
                              fileJson("resourcepacks/r.zip", "https://cdn.modrinth.com/data/r/r.zip", rp, "required") + "," +
                              fileJson("mods/server.jar", "https://cdn.modrinth.com/data/s/s.jar", "srv", "unsupported") + "," +
                              fileJson("../escape.jar", "https://cdn.modrinth.com/data/e/e.jar", "x", "required") + "," +
                              fileJson("mods/evil.jar", "https://evil.example/e.jar", "x", "required") + "]}";
    ImportPlan p;
    std::string err;
    check(import_parse_mrpack(index, p, err), "mrpack: index okunur");
    check(p.name == "Test Paketi" && p.mc == "1.21.1" && p.loader == "neoforge" && p.loaderVer == "21.1.77", "mrpack: ad, sürüm, NeoForge");
    check(p.files.size() == 3 && p.warnings.size() == 2, "mrpack: sunucu dosyası, ../ ve izinsiz adres atlandı");
    const fs::path pack = root / "test.mrpack";
    std::string zerr;
    check(zip_write(pack,
                    {{"modrinth.index.json", {}, index},
                     {"overrides/config/x.toml", {}, "x=1"},
                     {"overrides/mods/local.jar", {}, "LOCAL"},
                     {"overrides/options.txt", {}, "fov:0.5"},
                     {"client-overrides/options.txt", {}, "fov:1.0"},
                     {"overrides/../../kacis.txt", {}, "kotu"}},
                    zerr),
          "mrpack zip yazıldı");
    ImportPlan q;
    check(import_inspect_file(pack, q, err) && q.kind == "mrpack" && q.files.size() == 3, "mrpack: zip türü tanındı");
    ImportNet net;
    int calls = 0;
    net.download = [&](const std::string& url, const fs::path& dst, const std::string& sha1, std::string& e) {
        ++calls;
        const auto it = remote.find(url);
        if (it == remote.end()) return e = "404", false;
        if (!sha1.empty() && sha1_of(it->second) != sha1) return e = "sha1", false;
        put(dst, it->second);
        return true;
    };
    const fs::path mods = root / "cat" / "mods", game = root / "cat" / "game";
    ImportResult r;
    check(import_run(net, q, pack, mods, game, {}, nullptr, r, err), "mrpack: içe aktarıldı");
    check(get(mods / "a.jar") == jarA && get(mods / "b.jar") == jarB && get(game / "resourcepacks" / "r.zip") == rp,
          "mrpack: modlar mod klasörüne, kaynak paketi oyun klasörüne");
    check(get(mods / "local.jar") == "LOCAL" && get(game / "config" / "x.toml") == "x=1", "mrpack: overrides açıldı (jar -> mods)");
    check(get(game / "options.txt") == "fov:1.0", "mrpack: client-overrides öncekini ezer");
    check(!fs::exists(root / "kacis.txt") && !fs::exists(root / "cat" / "kacis.txt"), "mrpack: ../ içeren girdi dışarı yazılmadı");
    check(r.downloaded == 3 && r.sha256s.size() == 2, "mrpack: 3 indirme, 2 doğrulanmış jar onaylı");
    // Bozuk özet: zorunlu dosya tutmazsa işlem başarısız
    remote["https://cdn.modrinth.com/data/a/a.jar"] = "DEGISTI";
    ImportResult r2;
    check(!import_run(net, q, pack, root / "c2" / "mods", root / "c2" / "game", {}, nullptr, r2, err) && !fs::exists(root / "c2" / "mods" / "a.jar"),
          "mrpack: SHA-1 tutmayan zorunlu dosya reddedilir");
    remote["https://cdn.modrinth.com/data/a/a.jar"] = jarA;

    // ---- CurseForge ----
    const std::string man = R"({"minecraft":{"version":"1.20.1","modLoaders":[{"id":"forge-47.2.0","primary":true}]},
      "manifestType":"minecraftModpack","manifestVersion":1,"name":"CF Paketi","version":"1.0","author":"x",
      "files":[{"projectID":238222,"fileID":4712345,"required":true},{"projectID":100,"fileID":200,"required":true},
               {"projectID":300,"fileID":400,"required":false}],"overrides":"overrides"})";
    ImportPlan c;
    check(import_parse_cf_manifest(man, c, err) && c.kind == "curseforge" && c.mc == "1.20.1" && c.loader == "forge" &&
              c.loaderVer == "47.2.0" && c.files.size() == 3 && c.files[2].optional,
          "CF manifesti: sürüm, Forge, dosyalar");
    std::string lo, lv;
    check(import_parse_loader_id("neoforge-21.1.1", lo, lv) && lo == "neoforge" && lv == "21.1.1" &&
              import_parse_loader_id("fabric-0.16.10", lo, lv) && lo == "fabric",
          "CF yükleyici kimliği");
    // Anahtarsız yol: herkese açık yönlendirme, tür içerikten
    ImportNet cn;
    check(import_resolve_cf(cn, c, err) && c.files[0].urls.size() == 1 &&
              c.files[0].urls[0] == "https://www.curseforge.com/api/v1/mods/238222/files/4712345/download",
          "CF: anahtarsız indirme adresi");
    // Anahtarlı yol: API ad + SHA-1 + adres verir; dağıtıma kapalı dosyada adres yok -> yönlendirme yedeği
    ImportPlan c2;
    import_parse_cf_manifest(man, c2, err);
    std::string sentBody, sentKey;
    const std::string modJar = "cfmod";
    cn.cfApiKey = "KEY";
    cn.post = [&](const std::string& url, const std::string& body, const std::vector<std::string>& h) {
        sentBody = body;
        for (const auto& x : h)
            if (x.rfind("x-api-key: ", 0) == 0) sentKey = x.substr(11);
        HttpResult res;
        res.status = url == "https://api.curseforge.com/v1/mods/files" ? 200 : 404;
        res.body = R"({"data":[{"id":4712345,"modId":238222,"fileName":"jei-1.20.1.jar","fileLength":5,"downloadUrl":"https://edge.forgecdn.net/files/4712/345/jei-1.20.1.jar",
                     "hashes":[{"value":")" + sha1_of(modJar) + R"(","algo":1}]},{"id":200,"modId":100,"fileName":"ozel.jar","downloadUrl":null,"hashes":[]}]})";
        return res;
    };
    check(import_resolve_cf(cn, c2, err) && sentKey == "KEY" && sentBody == "{\"fileIds\":[4712345,200,400]}", "CF API isteği (anahtar, dosya kimlikleri)");
    check(c2.files[0].path == "mods/jei-1.20.1.jar" && c2.files[0].sha1 == sha1_of(modJar) && c2.files[0].urls.size() == 2 &&
              c2.files[0].urls[0].find("edge.forgecdn.net") != std::string::npos,
          "CF API: ad, SHA-1, adres (+ yedek)");
    check(c2.files[1].path == "mods/ozel.jar" && c2.files[1].urls.size() == 1, "CF: dağıtıma kapalı dosya yalnızca yönlendirmeyle denenir");
    // Çalıştır: içerikten tür (kaynak paketi zip'i mods'a değil resourcepacks'e)
    const fs::path rpzip = root / "rp.zip", modzip = root / "m.jar";
    zip_write(rpzip, {{"pack.mcmeta", {}, "{}"}, {"assets/x.png", {}, "p"}}, zerr);
    zip_write(modzip, {{"META-INF/mods.toml", {}, "x"}, {"a/B.class", {}, "c"}}, zerr);
    std::map<std::string, fs::path> cfFiles = {{"https://edge.forgecdn.net/files/4712/345/jei-1.20.1.jar", modzip},
                                               {"https://www.curseforge.com/api/v1/mods/100/files/200/download", rpzip}};
    ImportNet run;
    run.download = [&](const std::string& url, const fs::path& dst, const std::string& sha1, std::string& e) {
        const auto it = cfFiles.find(url);
        if (it == cfFiles.end()) return e = "404", false;
        if (!sha1.empty() && sha1_file(it->second) != sha1) return e = "sha1", false;
        fs::create_directories(dst.parent_path(), ec);
        fs::copy_file(it->second, dst, fs::copy_options::overwrite_existing, ec);
        return true;
    };
    c2.files[0].sha1 = sha1_file(modzip);
    const fs::path cfpack = root / "cf.zip";
    zip_write(cfpack, {{"manifest.json", {}, man}, {"overrides/config/c.cfg", {}, "c"}}, zerr);
    ImportResult cr;
    check(import_run(run, c2, cfpack, root / "cf" / "mods", root / "cf" / "game", {}, nullptr, cr, err), "CF: içe aktarıldı (eksik isteğe bağlı dosyayla)");
    check(fs::exists(root / "cf" / "mods" / "jei-1.20.1.jar") && fs::exists(root / "cf" / "game" / "resourcepacks" / "ozel.zip") &&
              get(root / "cf" / "game" / "config" / "c.cfg") == "c",
          "CF: mod mods'a, içerikten kaynak paketi resourcepacks'e, overrides açıldı");
    check(cr.manual.size() == 1 && cr.manual[0].find("curseforge.com/projects/300") != std::string::npos,
          "CF: indirilemeyen dosya elle indirme listesinde (sayfa adresiyle)");

    // ---- Prism / CF uygulaması / resmi launcher ----
    ImportPlan pr;
    check(import_parse_prism("InstanceType=OneSix\nname=Benim Paketim\n",
                             R"({"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.15.11"}]})", pr, err) &&
              pr.name == "Benim Paketim" && pr.mc == "1.20.1" && pr.loader == "fabric" && pr.loaderVer == "0.15.11",
          "Prism instance.cfg + mmc-pack.json");
    ImportPlan ci;
    check(import_parse_cf_instance(R"({"name":"ATM9","gameVersion":"1.20.1","baseModLoader":{"name":"forge-47.2.0","minecraftVersion":"1.20.1"}})", ci, err) &&
              ci.loader == "forge" && ci.loaderVer == "47.2.0" && ci.mc == "1.20.1",
          "CurseForge uygulaması minecraftinstance.json");
    const auto off = import_parse_official(R"({"profiles":{"a":{"name":"Fabric","lastVersionId":"fabric-loader-0.16.10-1.21.4","type":"custom"},
        "b":{"name":"Son","lastVersionId":"latest-release","type":"latest-release"},
        "c":{"name":"Saf Ozel","lastVersionId":"1.20.1","gameDir":"/oyun/ozel","type":"custom"},
        "d":{"name":"Saf","lastVersionId":"1.20.1","type":"custom"}}})", "/mc");
    check(off.size() == 2 && off[0].loader == "fabric" && off[0].mc == "1.21.4" && off[1].gameDir == fs::path("/oyun/ozel"),
          "resmi launcher: modlu ve özel klasörlü profiller (saf varsayılanlar atlanır)");
    // Prism zip dışa aktarımı
    const fs::path pz = root / "prism.zip";
    zip_write(pz, {{"Paket/instance.cfg", {}, "name=Zipli\n"},
                   {"Paket/mmc-pack.json", {}, R"({"components":[{"uid":"net.minecraft","version":"1.21.1"},{"uid":"net.neoforged","version":"21.1.77"}]})"},
                   {"Paket/.minecraft/mods/z.jar", {}, "Z"},
                   {"Paket/.minecraft/options.txt", {}, "o"}},
              zerr);
    ImportPlan pzp;
    check(import_inspect_file(pz, pzp, err) && pzp.kind == "prism-zip" && pzp.loader == "neoforge" && pzp.overridesDir == "Paket/.minecraft",
          "Prism zip dışa aktarımı tanındı");
    ImportResult pzr;
    check(import_run(net, pzp, pz, root / "pz" / "mods", root / "pz" / "game", {}, nullptr, pzr, err) && get(root / "pz" / "mods" / "z.jar") == "Z" &&
              get(root / "pz" / "game" / "options.txt") == "o",
          "Prism zip: dosyalar açıldı");
    // Diskte bulunan Prism instance'ı + taşıma
    const fs::path home = root / "home";
    put(home / ".local" / "share" / "PrismLauncher" / "instances" / "pvp" / "instance.cfg", "name=PvP\n");
    put(home / ".local" / "share" / "PrismLauncher" / "instances" / "pvp" / "mmc-pack.json",
        R"({"components":[{"uid":"net.minecraft","version":"1.8.9"}]})");
    put(home / ".local" / "share" / "PrismLauncher" / "instances" / "pvp" / ".minecraft" / "mods" / "m.jar", "M");
    put(home / ".local" / "share" / "PrismLauncher" / "instances" / "pvp" / ".minecraft" / "saves" / "Dunya" / "level.dat", "L");
    put(home / ".local" / "share" / "PrismLauncher" / "instances" / "pvp" / ".minecraft" / "options.txt", "opt");
    static std::string s_home;
    s_home = home.string();
    const auto found = import_find_sources(root / "mc", HostOs::Linux, [](const char* k) { return std::string(k) == "HOME" ? s_home : std::string(); });
    check(found.size() == 1 && found[0].kind == "prism" && found[0].mc == "1.8.9" && found[0].loader == "vanilla",
          "Prism instance'ı diskte bulundu");
    ImportPlan mp;
    ImportResult mr;
    ImportOptions noSaves;
    noSaves.copySaves = false;
    check(!found.empty() && import_plan_from_source(found[0], mp, err) &&
              import_run(net, mp, {}, root / "mig" / "mods", root / "mig" / "game", noSaves, nullptr, mr, err) &&
              get(root / "mig" / "mods" / "m.jar") == "M" && get(root / "mig" / "game" / "options.txt") == "opt" &&
              !fs::exists(root / "mig" / "game" / "saves"),
          "instance taşıma: modlar + ayarlar kopyalandı, dünyalar istenmedi");
    check(import_find_sources(root / "yok", HostOs::Linux, env_none).empty(), "kaynak yoksa boş liste");

    // ---- v7.4 mağaza: kaynak paketi / shader / veri paketi + CurseForge ----
    {
        const std::string u = pack_search_url(PackKind::Shader, "bsl", "1.21.4", 0);
        check(u.find("project_type%3Ashader") != std::string::npos && u.find("versions%3A1.21.4") != std::string::npos, "Modrinth shader araması");
        check(pack_loaders_json(PackKind::ResourcePack, "") == "[\"minecraft\"]" && pack_loaders_json(PackKind::DataPack, "") == "[\"datapack\"]",
              "paket türü yükleyicileri");
        const std::string vers = R"([{"version_type":"beta","game_versions":["1.21.4"],"files":[{"primary":true,"url":"https://cdn.modrinth.com/b.zip","filename":"b.zip","hashes":{"sha1":"1111111111111111111111111111111111111111","sha512":")" + std::string(128, 'a') + R"("},"size":3}]},
            {"version_type":"release","game_versions":["1.21.4"],"files":[{"primary":true,"url":"https://cdn.modrinth.com/r.zip","filename":"r.zip","hashes":{"sha1":"2222222222222222222222222222222222222222","sha512":")" + std::string(128, 'b') + R"("},"size":4}]}])";
        PackFileRef f;
        std::string e;
        check(pack_pick_version(PackKind::ResourcePack, vers, "1.21.4", f, e) && f.name == "r.zip" && pack_safe_modrinth(PackKind::ResourcePack, f, e),
              "Modrinth: kararlı sürüm seçilir, zip kabul");
        f.name = "r.jar";
        check(!pack_safe_modrinth(PackKind::ResourcePack, f, e), "kaynak paketinde .jar reddedilir");
        f.name = "../r.zip";
        check(!pack_safe_modrinth(PackKind::ResourcePack, f, e), "yol aşımı reddedilir");
        check(pack_dest_dir(PackKind::DataPack, "/g", "/m", "Dunya") == fs::path("/g") / "saves" / "Dunya" / "datapacks" &&
                  pack_dest_dir(PackKind::DataPack, "/g", "/m", "../x").empty() && pack_dest_dir(PackKind::Shader, "/g", "/m", "") == fs::path("/g") / "shaderpacks",
              "hedef klasörler (veri paketi dünyaya)");
        const std::string cu = cf_search_url(PackKind::Mod, "jei", "1.20.1", "neoforge", 20);
        check(cu.find("classId=6&") != std::string::npos && cu.find("modLoaderType=6") != std::string::npos && cu.find("index=20") != std::string::npos &&
                  cf_search_url(PackKind::Shader, "", "1.20.1", "fabric", 0).find("classId=6552") != std::string::npos,
              "CurseForge arama adresi (sınıf, yükleyici, sayfa)");
        std::vector<PackHit> hits;
        int total = 0;
        check(cf_parse_search(R"({"data":[{"id":238222,"name":"JEI","summary":"s","downloadCount":5,"authors":[{"name":"mezz"}],"links":{"websiteUrl":"https://www.curseforge.com/minecraft/mc-mods/jei"},
            "latestFilesIndexes":[{"gameVersion":"1.20.1","fileId":9,"releaseType":2},{"gameVersion":"1.20.1","fileId":8,"releaseType":1},{"gameVersion":"1.19.2","fileId":7,"releaseType":1}]}],
            "pagination":{"totalCount":1}})", "1.20.1", hits, total, e) && hits.size() == 1 && hits[0].cfFileId == 8 && hits[0].author == "mezz" && total == 1,
              "CurseForge arama yanıtı (sürüme uyan kararlı dosya)");
        PackFileRef cf;
        check(cf_parse_file(R"({"data":{"fileName":"jei.jar","downloadUrl":"https://edge.forgecdn.net/files/1/2/jei.jar","hashes":[{"value":"ABCDEF0123456789ABCDEF0123456789ABCDEF01","algo":1}]}})", cf, e) &&
                  cf.sha1 == "abcdef0123456789abcdef0123456789abcdef01" && pack_safe_cf(PackKind::Mod, cf, e),
              "CurseForge dosya yanıtı + güvenli adres");
        check(!cf_parse_file(R"({"data":{"fileName":"x.jar","downloadUrl":null,"hashes":[]}})", cf, e) && e == "manual", "CurseForge: dağıtım kapalı -> manual");
        cf.url = "https://evil.example/jei.jar";
        check(!pack_safe_cf(PackKind::Mod, cf, e), "CurseForge: forgecdn dışı adres reddedilir");
    }

    fs::remove_all(root, ec);
    std::printf("import: %s (%d hata)\n", g_fail == 0 ? "tum testler gecti" : "BASARISIZ", g_fail);
    return g_fail == 0 ? 0 : 1;
}

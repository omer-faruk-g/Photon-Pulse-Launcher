// modstore_test.cpp — v3.3 Modrinth mağaza (ağ yok, sahte Modrinth): arama/sürüm URL'leri, sürüm seçimi,
// SHA-512 doğrulamalı kurulum, bağımlılık zinciri (döngü ve zaten kurulu olanlar), dosya güvenliği, güncelleme.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <ctime>
#include <map>
#include <string>

#include "modstore.h"
#include "sha512.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static std::string sha512_of(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    return h.hex();
}

static const std::string kSha1 = std::string(40, 'a');

// Modrinth sürüm nesnesi (JSON).
static std::string version(const std::string& id, const std::string& project, const std::string& type, const std::string& mc,
                           const std::string& loader, const std::string& file, const std::string& content,
                           const std::string& deps = "") {
    return "{\"id\":\"" + id + "\",\"project_id\":\"" + project + "\",\"version_number\":\"" + id + "\",\"version_type\":\"" +
           type + "\",\"game_versions\":[\"" + mc + "\"],\"loaders\":[\"" + loader + "\"],\"files\":[{\"url\":\"https://cdn.modrinth.com/data/" +
           project + "/" + file + "\",\"filename\":\"" + file + "\",\"primary\":true,\"hashes\":{\"sha1\":\"" + kSha1 +
           "\",\"sha512\":\"" + sha512_of(content) + "\"}}],\"dependencies\":[" + deps + "]}";
}

struct Fake {
    std::map<std::string, std::string> get;    // url içeren anahtar -> gövde
    std::map<std::string, std::string> files;  // indirme url'si -> içerik
    std::string postBody, postResp;
    int gets = 0, downloads = 0;
    StoreNet net() {
        StoreNet n;
        n.get = [this](const std::string& url) {
            ++gets;
            HttpResult r;
            for (const auto& kv : get)
                if (url.find(kv.first) != std::string::npos) return r.status = 200, r.body = kv.second, r;
            r.status = 404;
            return r;
        };
        n.post = [this](const std::string&, const std::string& body) {
            postBody = body;
            HttpResult r;
            r.status = 200, r.body = postResp;
            return r;
        };
        n.download = [this](const std::string& url, const fs::path& dst, const std::string&, std::string& err) {
            ++downloads;
            const auto it = files.find(url);
            if (it == files.end()) return err = "404", false;
            fs::create_directories(dst.parent_path());
            return write_text(dst, it->second);
        };
        return n;
    }
};

int main() {
    // ---- URL'ler ----
    const std::string su = store_search_url("zoom mod", "1.21.7", "quilt", 20);
    check(su.find("https://api.modrinth.com/v2/search?query=zoom%20mod&facets=") == 0, "arama url");
    check(su.find("versions%3A1.21.7") != std::string::npos && su.find("categories%3Aquilt") != std::string::npos &&
              su.find("categories%3Afabric") != std::string::npos && su.find("project_type%3Amod") != std::string::npos,
          "arama facet'leri (quilt + fabric)");
    check(su.find("&offset=20") != std::string::npos && su.find("index=downloads") == std::string::npos, "sayfa + sirala");
    check(store_search_url("", "1.21.7", "fabric", 0).find("index=downloads") != std::string::npos, "bos sorgu: populer");
    check(store_versions_url("sodium", "1.21.7", "fabric") ==
              "https://api.modrinth.com/v2/project/sodium/version?loaders=%5B%22fabric%22%5D&game_versions=%5B%221.21.7%22%5D",
          "surum url");

    // ---- Arama yanıtı ----
    std::vector<StoreHit> hits;
    int total = 0;
    std::string err;
    check(store_parse_search("{\"hits\":[{\"project_id\":\"AANobbMI\",\"slug\":\"sodium\",\"title\":\"Sodium\",\"description\":\"fast\","
                             "\"author\":\"jellysquid3\",\"downloads\":12345678}],\"total_hits\":57}",
                             hits, total, err) &&
              hits.size() == 1 && hits[0].id == "AANobbMI" && hits[0].downloads == 12345678 && total == 57,
          "arama yaniti");
    check(!store_parse_search("{\"error\":\"x\"}", hits, total, err), "bozuk arama yaniti");

    // ---- Sürüm seçimi ----
    StoreVersion v;
    const std::string list = "[" + version("b2", "P", "beta", "1.21.7", "fabric", "p-b2.jar", "x") + "," +
                             version("r1", "P", "release", "1.21.7", "fabric", "p-r1.jar", "y") + "," +
                             version("r0", "P", "release", "1.21.6", "fabric", "p-r0.jar", "z") + "]";
    check(store_pick_version(list, "1.21.7", "fabric", v, err) && v.id == "r1", "en yeni kararli surum secilir");
    check(store_pick_version("[" + version("b2", "P", "beta", "1.21.7", "fabric", "p.jar", "x") + "]", "1.21.7", "fabric", v, err) &&
              v.id == "b2",
          "kararli yoksa en yeni");
    check(store_pick_version("[" + version("f", "P", "release", "1.21.7", "fabric", "p.jar", "x") + "]", "1.21.7", "quilt", v, err),
          "quilt fabric modunu kabul eder");
    check(!store_pick_version(list, "1.21.8", "fabric", v, err), "uyumlu surum yok");

    // ---- Dosya güvenliği ----
    StoreFile f{"https://cdn.modrinth.com/a.jar", "a.jar", kSha1, std::string(128, 'b')};
    check(store_safe_file(f, err), "guvenli dosya");
    f.name = "../a.jar";
    check(!store_safe_file(f, err), "yol kacisi reddedilir");
    f.name = "a.jar", f.url = "https://evil.example/a.jar";
    check(!store_safe_file(f, err), "yabanci indirme adresi reddedilir");

    // ---- Kurulum: A -> B (zorunlu) -> A (döngü); C isteğe bağlı (kurulmaz); D zaten kurulu (slug == mod kimliği) ----
    const fs::path root = fs::temp_directory_path() / ("ppl_store_test_" + std::to_string(std::time(nullptr)));
    const fs::path user = root / "mods";
    fs::create_directories(user);
    Fake fk;
    const std::string depB = "{\"project_id\":\"B\",\"dependency_type\":\"required\"}";
    const std::string depC = "{\"project_id\":\"C\",\"dependency_type\":\"optional\"}";
    const std::string depD = "{\"project_id\":\"D\",\"dependency_type\":\"required\"}";
    const std::string depA = "{\"project_id\":\"A\",\"dependency_type\":\"required\"}";
    fk.get["project/A/version"] = "[" + version("a1", "A", "release", "1.21.7", "fabric", "a-1.jar", "AAA", depB + "," + depC + "," + depD) + "]";
    fk.get["project/B/version"] = "[" + version("b1", "B", "release", "1.21.7", "fabric", "b-1.jar", "BBB", depA) + "]";
    fk.get["project/B"] = "{\"id\":\"B\",\"slug\":\"bee\"}";
    fk.get["project/D"] = "{\"id\":\"D\",\"slug\":\"fabric-api\"}";
    fk.files["https://cdn.modrinth.com/data/A/a-1.jar"] = "AAA";
    fk.files["https://cdn.modrinth.com/data/B/b-1.jar"] = "BBB";
    StoreInstalled inst;
    inst.modIds.insert("fabric-api");
    StoreInstallResult res;
    // "project/B" anahtarı "project/B/version" ile de eşleşir: önce sürüm listesi aranmalı -> sıralı map'te "project/B" önce.
    // Sahte get ilk eşleşeni döndürdüğü için sürüm isteğini ayırt etmek üzere anahtarlar ayrıştırılır:
    StoreNet net = fk.net();
    auto base = net.get;
    net.get = [&](const std::string& url) {
        if (url.find("/version?") != std::string::npos) {
            HttpResult r;
            for (const auto& kv : fk.get)
                if (kv.first.find("/version") != std::string::npos && url.find(kv.first) != std::string::npos)
                    return r.status = 200, r.body = kv.second, r;
            r.status = 404;
            return r;
        }
        HttpResult r;
        const std::string tail = url.substr(url.rfind('/') + 1);
        const auto it = fk.get.find("project/" + tail);
        if (it == fk.get.end()) return r.status = 404, r;
        return r.status = 200, r.body = it->second, r;
    };
    const bool ok = store_install(net, user, inst, "A", "1.21.7", "fabric", nullptr, res, err);
    check(ok, ("kurulum basarili " + err).c_str());
    check(res.installed.size() == 2 && fs::exists(user / "a-1.jar") && fs::exists(user / "b-1.jar"), "A ve zorunlu bagimliligi B kuruldu");
    check(!fs::exists(user / "c.jar") && res.skipped.size() == 1 && res.skipped[0] == "fabric-api",
          "istege bagli C kurulmaz, zaten kurulu D atlanir");
    check(inst.projects.count("A") && inst.projects.count("B"), "kurulanlar listeye eklenir");
    check(!fs::exists(user / ".ppl_dl" / "a-1.jar"), "gecici dosya kalmaz");

    // Aynı projeyi yeniden kurmak: indirme yok.
    const int before = fk.downloads;
    res = {};
    check(store_install(net, user, inst, "A", "1.21.7", "fabric", nullptr, res, err) && fk.downloads == before &&
              res.installed.empty(),
          "kurulu proje yeniden indirilmez");

    // SHA-512 uyuşmazlığı: dosya mod klasörüne girmez.
    fk.get["project/E/version"] = "[" + version("e1", "E", "release", "1.21.7", "fabric", "e-1.jar", "EEE") + "]";
    fk.files["https://cdn.modrinth.com/data/E/e-1.jar"] = "kurcalanmis";
    res = {};
    check(!store_install(net, user, inst, "E", "1.21.7", "fabric", nullptr, res, err) && !fs::exists(user / "e-1.jar") &&
              err.find("SHA-512") != std::string::npos,
          "SHA-512 uyusmazliginda kurulmaz");

    // ---- Kurulu modlar (version_files) ve güncelleme ----
    fk.postResp = "{\"" + sha512_of("AAA") + "\":{\"project_id\":\"A\"}}";
    StoreInstalled scanned;
    check(store_scan_installed(net, {user}, scanned, err) && scanned.projects.count("A") && scanned.userJars.size() == 2,
          "kurulu modlar SHA-512 ile taninir");
    check(fk.postBody.find("\"algorithm\":\"sha512\"") != std::string::npos, "version_files govdesi");

    fk.postResp = "{\"" + sha512_of("AAA") + "\":" + version("a2", "A", "release", "1.21.7", "fabric", "a-2.jar", "AAA2") + "," +
                  "\"" + sha512_of("BBB") + "\":" + version("b1", "B", "release", "1.21.7", "fabric", "b-1.jar", "BBB") + "}";
    std::vector<StoreUpdate> ups;
    check(store_check_updates(net, scanned, "1.21.7", "fabric", ups, err) && ups.size() == 1 && ups[0].oldFile == "a-1.jar" &&
              ups[0].ver.file.name == "a-2.jar",
          "yalnizca yeni surumu olan mod guncellenir");
    check(fk.postBody.find("\"game_versions\":[\"1.21.7\"]") != std::string::npos &&
              fk.postBody.find("\"loaders\":[\"fabric\"]") != std::string::npos,
          "update govdesi (loader + surum)");
    fk.files["https://cdn.modrinth.com/data/A/a-2.jar"] = "AAA2";
    check(store_apply_update(net, user, ups[0], err) && fs::exists(user / "a-2.jar") && !fs::exists(user / "a-1.jar") &&
              fs::exists(user / ".ppl_old" / "a-1.jar"),
          "guncelleme: yeni jar kurulur, eskisi .ppl_old");
    StoreUpdate bad = ups[0];
    bad.oldFile = "b-1.jar";
    bad.ver.file.url = "https://cdn.modrinth.com/data/A/yok.jar", bad.ver.file.name = "yok.jar";
    check(!store_apply_update(net, user, bad, err) && fs::exists(user / "b-1.jar"), "indirme basarisizsa eski jar yerinde kalir");

    std::error_code ec;
    fs::remove_all(root, ec);
    (void)base;
    std::printf("modstore: %s (%d hata)\n", g_fail ? "BASARISIZ" : "tum testler gecti", g_fail);
    return g_fail ? 1 : 0;
}

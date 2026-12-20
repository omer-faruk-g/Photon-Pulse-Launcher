// catalog_test.cpp — v4.1 Katalog Pazarı (ağ yok, sahte GitHub ve Modrinth): biçim denetimi ve kötü adres reddi,
// manifest gidiş-dönüşü, index yedeği (raw -> jsDelivr -> önbellek), manifest özeti, filtre, gönderim kodu ve Issue
// adresi, dört denetimli indirme (uyuşmayan dosya silinir), güncellemede eski jar'lar, kategori oluşturma ve sihirbaz.
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>

#include "catalog.h"
#include "catalog_pack.h"
#include "json.h"
#include "launch.h"
#include "sha256.h"
#include "sha512.h"

using namespace hl;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "OK  " : "HATA", what);
    if (!ok) ++g_fail;
}

static std::string h256(const std::string& s) {
    Sha256 h;
    h.update(s.data(), s.size());
    return h.hex();
}
static std::string h512(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    return h.hex();
}
static std::string h1(const std::string& s) {
    Sha1 h;
    h.update(s.data(), s.size());
    return h.hex();
}
static void put(const fs::path& p, const std::string& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary) << s;
}

static CatalogMod mod_of(const std::string& project, const std::string& version, const std::string& file, const std::string& body) {
    CatalogMod m;
    m.name = file, m.project = project, m.version = version, m.file = file;
    std::string enc;
    for (char c : file) enc += c == '+' ? std::string("%2B") : std::string(1, c);
    m.url = "https://cdn.modrinth.com/data/" + project + "/versions/" + version + "/" + enc;
    m.size = static_cast<long long>(body.size());
    m.sha1 = h1(body), m.sha512 = h512(body), m.sha256 = h256(body);
    return m;
}

static CatalogPack sample_pack(std::map<std::string, std::string>& files) {
    CatalogPack p;
    p.id = "pvp-boost-gamer42", p.name = "PvP Boost", p.author = "gamer42", p.tag = "pvp", p.mc = "1.21.8";
    p.description = "Hafif PvP paketi";
    p.xmxMb = 3072, p.hudCps = true, p.hudZoom = true, p.zoomKey = "V", p.zoomFactor = 6.f;
    p.quick = {{"F6", "/spawn"}, {"", "/home"}};
    p.bench.avgFps = 412, p.bench.low1Fps = 198, p.bench.gpu = "RTX 3060";
    const std::string a = "sodium-icerik", b = "zoom-icerik";
    files["sodium-fabric-0.7.3+mc1.21.8.jar"] = a, files["zoomify-2.14.jar"] = b;
    p.mods.push_back(mod_of("AANobbMI", "Ab12Cd34", "sodium-fabric-0.7.3+mc1.21.8.jar", a));
    p.mods.push_back(mod_of("w7ThoJFB", "Zz99Yy88", "zoomify-2.14.jar", b));
    return p;
}

static HttpResult ok(const std::string& body) {
    HttpResult r;
    r.status = 200, r.body = body;
    return r;
}
static HttpResult fail(int st) {
    HttpResult r;
    r.status = st;
    return r;
}

static void test_rules() {
    check(catalog_valid_id("pvp-boost") && !catalog_valid_id("-x") && !catalog_valid_id("Ab") && !catalog_valid_id("a_b"), "kimlik kurallari");
    check(catalog_valid_file("a+b-1.0.jar") && !catalog_valid_file("../x.jar") && !catalog_valid_file("x.zip") &&
              !catalog_valid_file(".x.jar") && !catalog_valid_file("a b.jar"),
          "dosya adi kurallari");
    check(catalog_valid_mc("1.21.8") && catalog_valid_mc("26.4") && !catalog_valid_mc("1.21 8") && !catalog_valid_mc(""), "mc surumu kurallari");
    CatalogMod m = mod_of("AANobbMI", "Ab12Cd34", "sodium+x.jar", "x");
    std::string err;
    check(catalog_safe_url(m, err), "gecerli cdn.modrinth.com adresi (%2B cozulur)");
    const std::string good = m.url;
    for (const std::string& bad : {std::string("http://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/sodium%2Bx.jar"),
                                   std::string("https://cdn.modrinth.com.evil.io/data/AANobbMI/versions/Ab12Cd34/sodium%2Bx.jar"),
                                   std::string("https://cdn.modrinth.com:8443/data/AANobbMI/versions/Ab12Cd34/sodium%2Bx.jar"),
                                   std::string("https://user@cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/sodium%2Bx.jar"),
                                   std::string("https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/../x/sodium%2Bx.jar"),
                                   std::string("https://cdn.modrinth.com/data/BBBBBBBB/versions/Ab12Cd34/sodium%2Bx.jar"),
                                   std::string("https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/other.jar"),
                                   std::string("https://cdn.modrinth.com/data/AANobbMI/versions/Ab12Cd34/sodium%2Bx.jar?x=1"),
                                   std::string("https://github.com/a/b/releases/download/sodium%2Bx.jar")}) {
        m.url = bad;
        if (catalog_safe_url(m, err)) std::printf("     kabul edilmemeliydi: %s\n", bad.c_str());
        check(!catalog_safe_url(m, err), "kotu adres reddedildi");
    }
    m.url = good;
}

static void test_pack_json() {
    std::map<std::string, std::string> files;
    const CatalogPack p = sample_pack(files);
    const std::string js = catalog_pack_json(p);
    CatalogPack r;
    std::string err;
    check(catalog_parse_pack(js, r, err), "manifest gidis-donusu ayristirildi");
    check(r.id == p.id && r.name == p.name && r.author == "gamer42" && r.tag == "pvp" && r.mc == "1.21.8" && r.xmxMb == 3072 &&
              r.hudCps && r.hudZoom && !r.hudPing && r.zoomKey == "V" && r.zoomFactor == 6.f,
          "ayarlar korundu");
    check(r.quick.size() == 2 && r.quick[0].key == "F6" && r.quick[1].key.empty() && r.quick[1].cmd == "/home", "kisa komutlar korundu");
    check(r.mods.size() == 2 && r.mods[0].sha256 == p.mods[0].sha256 && r.mods[0].url == p.mods[0].url && r.mods[1].size == p.mods[1].size,
          "modlar ve ozetler korundu");
    check(r.bench.avgFps == 412 && r.bench.gpu == "RTX 3060", "benchmark korundu");
    check(catalog_pack_json(r) == js, "yeniden yazim ayni bayt");
    check(js.size() < 3000, "iki modluk manifest kucuk");

    auto rejects = [&](CatalogPack x, const char* what) {
        CatalogPack o;
        std::string e;
        check(!catalog_parse_pack(catalog_pack_json(x), o, e), what);
    };
    CatalogPack x = p;
    x.tag = "hile";
    rejects(x, "bilinmeyen etiket reddedildi");
    x = p, x.xmxMb = 512;
    rejects(x, "RAM alt siniri");
    x = p, x.xmxMb = 32768;
    rejects(x, "RAM ust siniri");
    x = p, x.quick.assign(10, QuickCmd{"", "/a"});
    rejects(x, "en cok 9 kisa komut");
    x = p, x.quick = {{"F6", "spawn"}};
    rejects(x, "kisa komut / ile baslamali");
    x = p, x.mods.push_back(x.mods[0]);
    rejects(x, "ayni mod iki kez");
    x = p, x.mods.push_back(mod_of("AANobbMI", "Ab12Cd34", "hybridengine-4.1.0.jar", "motor"));
    rejects(x, "HybridEngine jar'i manifeste girmez");
    x = p, x.mods[0].sha256 = "abc";
    rejects(x, "eksik sha256");
    x = p, x.mods.clear();
    rejects(x, "bos mod listesi");
    x = p;
    for (int i = 0; i < 151; ++i) {
        char f[32], v[16];
        std::snprintf(f, sizeof(f), "m%03d.jar", i), std::snprintf(v, sizeof(v), "V%07d", i);
        x.mods.push_back(mod_of("AANobbMI", v, f, f));
    }
    rejects(x, "150 mod siniri");
    CatalogPack o;
    check(!catalog_parse_pack(std::string(kCatMaxManifest + 1, ' '), o, err), "96 KB siniri");
}

static std::string index_json(const std::string& sha, long long bytes, const std::string& extra = "") {
    return "{\"format\":\"ppl-catalog/1\",\"updated\":\"2026-12-20\",\"packs\":[" + extra +
           "{\"id\":\"pvp-boost-gamer42\",\"name\":\"PvP Boost\",\"author\":\"gamer42\",\"tag\":\"pvp\",\"mc\":\"1.21.8\","
           "\"loader\":\"fabric\",\"mods\":2,\"bench\":{\"avgFps\":412,\"low1Fps\":198,\"gpu\":\"RTX 3060\"},"
           "\"manifest\":\"packs/pvp-boost-gamer42.pplpack.json\",\"sha256\":\"" +
           sha + "\",\"bytes\":" + std::to_string(bytes) + ",\"updated\":\"2026-12-19\",\"status\":\"ok\"}]}";
}

static void test_index_and_fetch(const fs::path& tmp) {
    std::map<std::string, std::string> files;
    const std::string manifest = catalog_pack_json(sample_pack(files));
    const std::string sha = h256(manifest);
    const std::string bad = "{\"id\":\"../x\",\"name\":\"X\",\"tag\":\"pvp\",\"mc\":\"1.21.8\",\"mods\":1,\"manifest\":\"packs/../x\",\"sha256\":\"" +
                            sha + "\",\"bytes\":10},";
    CatalogIndex idx;
    std::string err;
    check(catalog_parse_index(index_json(sha, manifest.size(), bad), idx, err) && idx.packs.size() == 1, "bozuk kayit atlandi, gecerli kaldi");
    check(!catalog_parse_index("{\"format\":\"ppl-catalog/9\",\"packs\":[]}", idx, err), "bilinmeyen index bicimi reddedildi");

    const fs::path cache = tmp / "cache" / "index.json";
    std::vector<std::string> asked;
    std::map<std::string, HttpResult> web;
    CatalogNet net;
    net.get = [&](const std::string& url) {
        asked.push_back(url);
        return web.count(url) ? web[url] : fail(404);
    };
    web[catalog_raw_url("catalog-index.json")] = fail(429);
    web[catalog_cdn_url("catalog-index.json")] = ok(index_json(sha, manifest.size()));
    bool fromCache = true;
    check(catalog_fetch_index(net, cache, idx, fromCache, err) && !fromCache && idx.packs.size() == 1, "raw 429 -> jsDelivr yedegi");
    check(asked.size() == 2 && asked[0].find("raw.githubusercontent.com/omer-faruk-g/PPL-Catalog/main/") != std::string::npos &&
              asked[1].find("cdn.jsdelivr.net/gh/omer-faruk-g/PPL-Catalog@main/") != std::string::npos,
          "adresler dogru depo");
    web.clear();
    check(catalog_fetch_index(net, cache, idx, fromCache, err) && fromCache && idx.packs.size() == 1, "ag yok -> son kopya");
    std::error_code ec;
    fs::remove(cache, ec);
    check(!catalog_fetch_index(net, cache, idx, fromCache, err), "ag ve kopya yok -> hata");

    // Manifest: raw eski kopya (ozet tutmaz) -> jsDelivr dogru kopya
    web[catalog_raw_url("catalog-index.json")] = ok(index_json(sha, manifest.size()));
    catalog_fetch_index(net, cache, idx, fromCache, err);
    const CatalogEntry e = idx.packs[0];
    web[catalog_raw_url(e.manifest)] = ok(manifest + " ");
    web[catalog_cdn_url(e.manifest)] = ok(manifest);
    CatalogPack p;
    std::string raw;
    check(catalog_fetch_pack(net, e, p, raw, err) && raw == manifest && p.mods.size() == 2, "eski manifest atlandi, dogrusu alindi");
    web[catalog_cdn_url(e.manifest)] = ok(manifest + "  ");
    check(!catalog_fetch_pack(net, e, p, raw, err) && err.find("SHA-256") != std::string::npos, "ozet tutmayan manifest reddedildi");
    CatalogEntry e2 = e;
    e2.manifest = "packs/../../x.json";
    check(!catalog_fetch_pack(net, e2, p, raw, err), "manifest yolu disari cikamaz");
}

static void test_filter() {
    CatalogIndex idx;
    auto add = [&](const char* id, const char* name, const char* tag, const char* mc, int mods, double fps, const char* upd, bool broken) {
        CatalogEntry e;
        e.id = id, e.name = name, e.author = "yapimci", e.tag = tag, e.mc = mc, e.mods = mods, e.bench.avgFps = fps, e.updated = upd;
        e.broken = broken;
        idx.packs.push_back(e);
    };
    add("a", "PvP Hafif", "pvp", "1.21.8", 10, 400, "2026-12-01", false);
    add("b", "Survival Plus", "survival", "1.21.11", 40, 150, "2026-12-10", false);
    add("c", "Eski PvP", "pvp", "1.21.8", 5, 900, "2026-12-11", true);
    add("d", "Mobil Lite", "mobile", "26.4", 8, 90, "2026-12-05", false);
    CatalogFilter f;
    auto ids = [&](const std::vector<std::size_t>& v) {
        std::string s;
        for (auto i : v) s += idx.packs[i].id;
        return s;
    };
    check(ids(catalog_filter(idx, f)) == "bdac", "en yeni, bozuk sonda");
    f.tag = "pvp";
    check(ids(catalog_filter(idx, f)) == "ac", "etiket filtresi");
    f = {}, f.mc = "1.21.11";
    check(ids(catalog_filter(idx, f)) == "b", "surum filtresi");
    f = {}, f.query = "pvp";
    check(ids(catalog_filter(idx, f)) == "ac", "arama (buyuk/kucuk harf)");
    f = {}, f.sort = 1;
    check(ids(catalog_filter(idx, f)) == "abdc", "en yuksek FPS");
    f = {}, f.sort = 2;
    check(ids(catalog_filter(idx, f)) == "dabc", "en az mod");
    const auto mcs = catalog_mc_list(idx);
    check(mcs.size() == 3 && mcs[0] == "26.4" && mcs[1] == "1.21.11" && mcs[2] == "1.21.8", "surum listesi yeniden eskiye");
}

static void test_submit() {
    std::map<std::string, std::string> files;
    CatalogPack p = sample_pack(files);
    p.description = "satir1\nsatir2";
    const std::string code = catalog_submit_code(p);
    const std::string want = "PPLPACK1\nname=PvP Boost\ntag=pvp\nmc=1.21.8\nloader=fabric\nxmx=3072\nhud=fps,cps,zoom\nzoom=V 6.00\n"
                             "q=F6 /spawn\nq=- /home\ndesc=satir1 satir2\nbench=412.0 198.0 RTX 3060\nv=AANobbMI/Ab12Cd34/" +
                             p.mods[0].sha512.substr(0, 16) + "\nv=w7ThoJFB/Zz99Yy88/" + p.mods[1].sha512.substr(0, 16) + "\n";
    check(code == want, "gonderim kodu bicimi");
    check(code.find(';') == std::string::npos, "gonderim kodunda ; yok");
    bool fits = false;
    const std::string url = catalog_issue_url(p, code, fits);
    check(fits && url.rfind("https://github.com/omer-faruk-g/PPL-Catalog/issues/new?template=paket.yml&title=", 0) == 0 &&
              url.find("&code=PPLPACK1%0A") != std::string::npos,
          "Issue adresi onceden doldurulur");
    for (int i = 0; i < 150; ++i) p.mods.push_back(p.mods[0]);
    const std::string big = catalog_issue_url(p, catalog_submit_code(p), fits);
    check(!fits && big.find("&code=") == std::string::npos && big.size() < 200, "uzun kod adrese konmaz (panoya)");
}

static void test_download(const fs::path& tmp) {
    std::map<std::string, std::string> files;
    CatalogPack p = sample_pack(files);
    std::map<std::string, std::string> cdn;
    for (const auto& m : p.mods) cdn[m.url] = files[m.file];
    std::mutex mu;
    int downloads = 0;
    CatalogNet net;
    net.download = [&](const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err) {
        std::string body;
        {
            std::lock_guard<std::mutex> l(mu);
            ++downloads;
            if (!cdn.count(url)) return err = "404", false;
            body = cdn[url];
        }
        if (!sha1.empty() && h1(body) != sha1) return err = "SHA-1 uyusmuyor", false;
        put(dst, body);
        return true;
    };
    const fs::path mods = tmp / "inst" / "mods";
    CatalogInstallOut out;
    std::string err;
    check(catalog_download_mods(net, p, mods, nullptr, out, err) && out.downloaded == 2 && out.sha256s.size() == 2, "iki mod indirildi");
    std::string s;
    check(read_text(mods / "sodium-fabric-0.7.3+mc1.21.8.jar", s) && s == "sodium-icerik" && !fs::exists(mods / ".ppl_dl"),
          "dosya yerinde, gecici klasor temiz");
    CatalogInstallOut again;
    check(catalog_download_mods(net, p, mods, nullptr, again, err) && again.reused == 2 && again.downloaded == 0, "zaten kurulu: indirilmedi");

    // CDN farklı içerik verirse (SHA-1 tutsa bile SHA-512/256 tutmaz): dosya silinir, kurulum durur.
    CatalogPack q = p;
    q.mods[1] = mod_of("w7ThoJFB", "Qq11Ww22", "evil.jar", "beklenen");
    cdn[q.mods[1].url] = "beklenen";
    q.mods[1].sha512 = h512("baska"), q.mods[1].sha256 = h256("baska");
    const fs::path mods2 = tmp / "inst2" / "mods";
    CatalogInstallOut o2;
    check(!catalog_download_mods(net, q, mods2, nullptr, o2, err) && err.find("evil.jar") != std::string::npos, "ozet tutmayan indirme reddedildi");
    check(!fs::exists(mods2 / "evil.jar") && !fs::exists(mods2 / ".ppl_dl" / "evil.jar"), "uyusmayan dosya silindi");
    q.mods[1] = mod_of("w7ThoJFB", "Qq11Ww22", "boy.jar", "abc");
    cdn[q.mods[1].url] = "abcd";
    q.mods[1].sha1 = h1("abcd");
    check(!catalog_download_mods(net, q, mods2, nullptr, o2, err) && err.find("boyut") != std::string::npos, "boyut tutmayan dosya reddedildi");

    // Güncelleme: yeni pakette olmayan zoomify .ppl_old'a, kullanıcının aynı adlı başka jar'ı yerinde kalır.
    CatalogPack nw = p;
    nw.mods.pop_back();
    put(mods / "kendi.jar", "kullanici");
    CatalogPack old = p;
    old.mods.push_back(mod_of("AANobbMI", "Kk00Kk00", "kendi.jar", "paketteki-baska"));
    check(catalog_retire_old(old, nw, mods) == 1 && fs::exists(mods / ".ppl_old" / "zoomify-2.14.jar") && fs::exists(mods / "kendi.jar"),
          "eski jar .ppl_old'a, kullanici jar'i yerinde");
}

static void test_category(const fs::path& tmp) {
    Config c;
    c.mcDir = U(tmp / "mc");
    category_migrate(c);
    std::map<std::string, std::string> files;
    CatalogPack p = sample_pack(files);
    p.name = "PvP";  // var olan kategori adıyla çakışır
    const std::string id = catalog_make_category(c, p, "ab");
    const Category* k = category_find(c, id);
    check(k && k->name == "PvP (2)" && !k->legacy, "ad cakismasi (2) eklendi");
    check(k && k->selMc == "1.21.8" && !k->autoVersion && k->xmxMb == 3072 && k->hudCps && k->zoomKey == "V" && k->quick.size() == 2,
          "ayarlar manifestten");
    check(k && k->catalogId == p.id && k->catalogSha256 == "ab" && k->catalogPending, "katalog bagi ve yarim kurulum isareti");
    check(catalog_saved_manifest(c, id) == tmp / "mc" / "photonpulse" / "categories" / id / "catalog.pplpack.json", "manifest kopyasi yolu");
    Json j;
    std::string err;
    check(json_parse("{" + categories_json(c) + "\"x\":0}", j, &err), "launcher.json yazildi");
    Config d;
    categories_read(j, d);
    const Category* r = category_find(d, id);
    check(r && r->catalogId == p.id && r->catalogSha256 == "ab" && r->catalogPending, "katalog alanlari gidis-donus");
    const std::string copy = category_add(c, "Kopya");
    category_apply(c, id);
    const std::string copy2 = category_add(c, "Kopya2");
    check(category_find(c, copy2) && category_find(c, copy2)->catalogId.empty(), "yeni kategori katalog bagini kopyalamaz");
    (void)copy;
}

static void test_wizard(const fs::path& tmp) {
    const fs::path user = tmp / "wiz" / "mods", prof = tmp / "wiz" / "game" / "mods";
    put(user / "sodium.jar", "sodium-icerik");
    put(prof / "sodium-kopya.jar", "sodium-icerik");  // aynı jar iki klasörde: bir kez
    put(user / "ozel.jar", "ozel-icerik");
    put(user / "eski.jar", "eski-icerik");
    put(user / "hybridengine-4.1.0.jar", "motor");
    put(user / "not-a-jar.txt", "x");
    auto ver = [](const std::string& body, const std::string& proj, const std::string& id, const std::string& file, const std::string& mc) {
        return "\"" + h512(body) + "\":{\"id\":\"" + id + "\",\"project_id\":\"" + proj + "\",\"name\":\"" + file +
               " v1\",\"game_versions\":[\"" + mc + "\"],\"loaders\":[\"fabric\"],\"files\":[{\"url\":\"https://cdn.modrinth.com/data/" +
               proj + "/versions/" + id + "/" + file + "\",\"filename\":\"" + file + "\",\"size\":" + std::to_string(body.size()) +
               ",\"primary\":true,\"hashes\":{\"sha1\":\"" + h1(body) + "\",\"sha512\":\"" + h512(body) + "\"}}]}";
    };
    const std::string resp = "{" + ver("sodium-icerik", "AANobbMI", "Ab12Cd34", "sodium-fabric-0.7.3.jar", "1.21.8") + "," +
                             ver("eski-icerik", "w7ThoJFB", "Zz99Yy88", "eski.jar", "1.20.1") + "}";
    std::string sent;
    CatalogPost post = [&](const std::string& url, const std::string& body, std::string& r) {
        if (url != "https://api.modrinth.com/v2/version_files") return false;
        sent = body, r = resp;
        return true;
    };
    PackScan s;
    std::string err;
    check(catalog_pack_scan({user, prof}, "1.21.8", "fabric", post, nullptr, s, err), "tarama tamam");
    check(s.jars.size() == 4 && s.included() == 1, "4 jar (kopya bir kez), 1 pakete girer");
    check(sent.find("\"algorithm\":\"sha512\"") != std::string::npos && sent.find(h512("motor")) == std::string::npos,
          "Modrinth'e SHA-512 ile soruldu, motor sorulmadi");
    std::map<std::string, std::string> why;
    for (const auto& j : s.jars) why[j.file] = j.known ? "girer" : j.reason;
    check(why["ozel.jar"].find("bulunamad") != std::string::npos, "Modrinth'te olmayan jar disarida");
    check(why["eski.jar"].find("uyumlu") != std::string::npos, "uyumsuz surum disarida");
    check(why["hybridengine-4.1.0.jar"].find("HybridEngine") != std::string::npos, "HybridEngine disarida");
    Category k;
    k.selLoader = "fabric", k.xmxMb = 6144, k.hudPing = true, k.quick = {{"F7", "/tpa"}};
    const CatalogPack p = catalog_pack_build(s, k, "1.21.8", "Benim Paketim!", "smp", "aciklama", CatalogBench{});
    check(p.id == "benim-paketim" && p.mods.size() == 1 && p.mods[0].file == "sodium-fabric-0.7.3.jar" &&
              p.mods[0].sha256 == h256("sodium-icerik") && p.xmxMb == 6144 && p.hudPing,
          "manifest kategori ayarlariyla kuruldu");
    CatalogPack back;
    check(catalog_parse_pack(catalog_pack_json(p), back, err), "sihirbaz ciktisi kurallardan gecer");
    fs::path out;
    check(catalog_pack_write(tmp / "wiz" / "mc", p, out, err) && out.filename() == "benim-paketim.pplpack.json", "dosya yazildi");
    CatalogPost down = [](const std::string&, const std::string&, std::string&) { return false; };
    check(!catalog_pack_scan({user}, "1.21.8", "fabric", down, nullptr, s, err), "Modrinth yoksa paket olusmaz");
    check(catalog_pack_id("Çok   Güzel -- Paket") == "cok-guzel-paket" && catalog_pack_id("!!") == "paket", "kimlik uretimi");
}

// v7.7 "Senin GPU'nda kaç FPS?": anahtar kuralı PPL-Catalog scripts/test/catalog.test.mjs GPU_KEYS ile birebir aynı örnekler.
static void test_fps() {
    const char* keys[][2] = {
        {"NVIDIA GeForce RTX 3060/PCIe/SSE2", "geforce rtx 3060"},
        {"NVIDIA GeForce RTX 3060", "geforce rtx 3060"},
        {"NVIDIA GeForce RTX 3060 Laptop GPU/PCIe/SSE2", "geforce rtx 3060 laptop"},
        {"AMD Radeon RX 6600 (radeonsi, navi23, LLVM 15.0.7, DRM 3.49, 6.1.0)", "radeon rx 6600"},
        {"Radeon RX 580 Series", "radeon rx 580 series"},
        {"Mesa Intel(R) UHD Graphics 620 (KBL GT2)", "uhd graphics 620"},
        {"Intel(R) UHD Graphics 620", "uhd graphics 620"},
        {"Adreno (TM) 830", "adreno 830"},
        {"Mali-G715", "mali g715"},
        {"", ""},
    };
    bool all = true;
    for (auto& k : keys)
        if (catalog_gpu_key(k[0]) != k[1]) all = false, std::printf("  anahtar: '%s' -> '%s'\n", k[0], catalog_gpu_key(k[0]).c_str());
    check(all, "ekran karti anahtari JS ile ayni");
    check(catalog_gpu_software(catalog_gpu_key("llvmpipe (LLVM 15.0.7, 256 bits)")), "yazilimsal cizici taninir");

    // Index'te fps satırları okunur, bozuk satır atlanır.
    const std::string sha(64, 'a');
    std::string body = R"({"format":"ppl-catalog/1","updated":"x","packs":[{"id":"paket-a","name":"A","tag":"pvp","mc":"1.21.8","mods":3,
      "manifest":"packs/paket-a.pplpack.json","sha256":")" + sha + R"(","bytes":900,
      "fps":[{"gpu":"NVIDIA GeForce RTX 3060","avg":300,"low1":150,"n":4},{"gpu":"Intel(R) UHD Graphics 620","avg":60,"low1":30,"n":2},
             {"gpu":"","avg":1,"low1":1,"n":1},{"gpu":"Radeon RX 6600","avg":-5,"low1":1,"n":1}]},
     {"id":"paket-b","name":"B","tag":"pvp","mc":"1.21.8","mods":3,"manifest":"packs/paket-b.pplpack.json","sha256":")" + sha + R"(","bytes":900,
      "fps":[{"gpu":"Intel(R) UHD Graphics 620","avg":40,"low1":20,"n":3}]}]})";
    CatalogIndex idx;
    std::string err;
    check(catalog_parse_index(body, idx, err) && idx.packs.size() == 2 && idx.packs[0].fps.size() == 2, "fps satirlari okunur, bozuklar atlanir");
    const CatalogEntry& a = idx.packs[0];
    const CatalogEntry& b = idx.packs[1];

    FpsEstimate e = catalog_fps_estimate(idx, a, "geforce rtx 3060", {});
    check(e.kind == FpsEstimate::Same && e.avg == 300 && e.n == 4, "ayni kart: topluluk medyani");
    e = catalog_fps_estimate(idx, a, "radeon rx 6600", {});
    check(e.kind == FpsEstimate::None, "karti hic olculmemis: tahmin yok");
    // RX 6600 kullanıcısı B'yi kendisi ölçtü: 80 FPS. Intel B'de 40 -> RX 6600 = 2x Intel; Intel A'da 60 -> tahmin 120.
    e = catalog_fps_estimate(idx, a, "radeon rx 6600", {{"paket-b", 80, 40}});
    check(e.kind == FpsEstimate::Scaled && e.avg > 119.9 && e.avg < 120.1 && e.low1 > 59.9 && e.n == 1, "oranla tahmin");
    e = catalog_fps_estimate(idx, b, "geforce rtx 3060", {{"paket-b", 250, 120}});
    check(e.kind == FpsEstimate::Own && e.avg == 250, "kendi olcumu once gelir");
    // Kod ve adres: Issue formuna giden metin, sha ilk 16, %1 düşük ortalamayı aşmaz.
    const std::string code = catalog_fps_code("paket-a", std::string(64, 'B'), "NVIDIA GeForce RTX 3060/PCIe/SSE2", "1.21.8", 241.46, 300, 60.2);
    check(code == "PPLFPS1\npack=paket-a\nsha=bbbbbbbbbbbbbbbb\ngpu=NVIDIA GeForce RTX 3060/PCIe/SSE2\nmc=1.21.8\navg=241.5\nlow1=241.5\nsec=60",
          "PPLFPS1 kodu");
    const std::string url = catalog_fps_issue_url("A", code);
    check(url.rfind("https://github.com/omer-faruk-g/PPL-Catalog/issues/new?template=fps.yml&title=", 0) == 0 &&
              url.find('\n') == std::string::npos && url.size() < kCatMaxIssueUrl,
          "fps Issue adresi");
}

int main() {
    test_fps();
    const fs::path tmp = fs::temp_directory_path() / "ppl_catalog_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    test_rules();
    test_pack_json();
    test_index_and_fetch(tmp);
    test_filter();
    test_submit();
    test_download(tmp);
    test_category(tmp);
    test_wizard(tmp);
    fs::remove_all(tmp, ec);
    std::printf(g_fail ? "\n%d test BASARISIZ\n" : "\nTum testler gecti\n", g_fail);
    return g_fail ? 1 : 0;
}

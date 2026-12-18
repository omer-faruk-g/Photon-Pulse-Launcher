// versions.cpp — bkz. versions.h
#include "versions.h"

#include <algorithm>
#include <set>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <mutex>
#include <thread>

#include "json.h"
#include "launch.h"
#include "net.h"
#include "secure.h"
#include "sha256.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace hl {
namespace {

constexpr const char* kManifest = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
constexpr const char* kRuntimeAll =
    "https://launchermeta.mojang.com/v1/products/java-runtime/2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json";
constexpr const char* kAssetBase = "https://resources.download.minecraft.net/";

const char* runtime_platform() { return mojang_runtime_platform(host_os(), host_arch()); }

bool get_json(const std::string& url, Json& j, std::string& err) {
    HttpResult r = http_get(url);
    if (!r.ok()) {
        err = (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err) + ": " + url;
        return false;
    }
    if (!json_parse(r.body, j, &err)) {
        err = "JSON okunamadi (" + url + "): " + err;
        return false;
    }
    return true;
}

// Dosya yoksa ya da boyutu farklıysa indirir. size < 0: boyut bilinmiyor (yalnızca varlık kontrolü).
bool ensure(const std::string& url, const fs::path& dst, const std::string& sha1, long long size, Job& job,
            std::string& err) {
    std::error_code ec;
    if (fs::exists(dst, ec)) {
        if (size < 0) return true;
        if (static_cast<long long>(fs::file_size(dst, ec)) == size) return true;
    }
    return http_download(url, dst, sha1, err, &job.cancel);
}

struct Item {
    std::string url, sha1;
    long long   size = -1;
    fs::path    dst;
    bool        exec = false;
};

// Paralel indirme (8 iş parçacığı, yalnızca bu kurulum süresince). İlk hata tümünü durdurur.
bool fetch_all(std::vector<Item> items, Job& job, std::string& err) {
    // v7.2: aynı hedef birden çok kez gelebilir (1.14-1.18 sürüm JSON'unda LWJGL iki kez, aynı ses birden çok adla):
    // iki iş parçacığı aynı .part dosyasına yazıp birbirinin taşımasını bozmasın diye hedef başına bir indirme.
    std::set<fs::path> seen;
    items.erase(std::remove_if(items.begin(), items.end(), [&](const Item& it) { return !seen.insert(it.dst).second; }),
                items.end());
    job.total = static_cast<int>(items.size());
    std::atomic<std::size_t> next{0};
    std::mutex m;
    std::string firstErr;
    auto worker = [&] {
        for (;;) {
            const std::size_t i = next++;
            if (i >= items.size() || job.cancel) return;
            std::string e;
            if (!ensure(items[i].url, items[i].dst, items[i].sha1, items[i].size, job, e)) {
                std::lock_guard<std::mutex> l(m);
                if (firstErr.empty()) firstErr = e;
                job.cancel = true;
                return;
            }
#ifndef _WIN32
            if (items[i].exec) ::chmod(items[i].dst.c_str(), 0755);
#endif
            ++job.done;
        }
    };
    std::vector<std::thread> pool;
    for (int t = 0; t < 8; ++t) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    if (!firstErr.empty()) {
        err = firstErr;
        return false;
    }
    if (job.cancel) {
        err = "Iptal edildi";
        return false;
    }
    return true;
}

#ifndef _WIN32
// Java çalışma ortamındaki sembolik bağ: göreli olmalı ve çözüldüğünde runtime klasöründe kalmalı.
bool link_target_ok(const fs::path& root, const std::string& path, const std::string& target) {
    if (target.empty() || target[0] == '/' || target[0] == '\\' || target.find(':') != std::string::npos) return false;
    const fs::path at = (root / P(path)).parent_path() / P(target);
    const fs::path norm = at.lexically_normal(), r = root.lexically_normal();
    const auto rel = norm.lexically_relative(r);
    return !rel.empty() && *rel.begin() != "..";
}
#endif

bool install_vanilla(const fs::path& mc, const McVersion& v, Job& job, Json& vj, std::string& err, const fs::path& gameDir) {
    if (!safe_name(v.id)) return err = "Gecersiz surum kimligi: " + v.id, false;  // v6.2: versions/<id> dışına yazılmaz
    const fs::path dir = mc / "versions" / v.id;
    job.stage("Surum bilgisi: " + v.id);
    if (!ensure(v.url, dir / (v.id + ".json"), v.sha1, -1, job, err)) return false;
    std::string text;
    if (!read_text(dir / (v.id + ".json"), text) || !json_parse(text, vj, &err)) {
        err = "Surum JSON'u okunamadi: " + v.id;
        return false;
    }
    std::vector<Item> items;
    const Json& client = vj["downloads"]["client"];
    items.push_back({client["url"].str(), client["sha1"].str(), static_cast<long long>(client["size"].num(-1)),
                     dir / (v.id + ".jar")});
    for (const Json& lib : vj["libraries"].a) {
        if (!rules_allow(lib["rules"])) continue;
        // v7.2: 1.19 öncesi yerel kütüphaneler (LWJGL 2/3, jinput...) sınıflandırıcı arşivi olarak gelir.
        const std::string cls = native_classifier(lib, host_os());
        const Json& n = cls.empty() ? Json() : lib["downloads"]["classifiers"][cls.c_str()];
        if (n.type == Json::Obj && !n["url"].str().empty()) {
            if (!safe_rel_path(n["path"].str())) return err = "Gecersiz kutuphane yolu: " + n["path"].str(), false;
            items.push_back({n["url"].str(), n["sha1"].str(), static_cast<long long>(n["size"].num(-1)),
                             mc / "libraries" / P(n["path"].str())});
        }
        const Json& a = lib["downloads"]["artifact"];
        if (a.type != Json::Obj || a["url"].str().empty()) continue;
        if (!safe_rel_path(a["path"].str())) return err = "Gecersiz kutuphane yolu: " + a["path"].str(), false;
        items.push_back({a["url"].str(), a["sha1"].str(), static_cast<long long>(a["size"].num(-1)),
                         mc / "libraries" / P(a["path"].str())});
    }
    // Ses/doku dizini ve nesneleri
    const Json& ai = vj["assetIndex"];
    if (!safe_name(ai["id"].str() + ".json")) return err = "Gecersiz asset dizini: " + ai["id"].str(), false;
    const fs::path idx = mc / "assets" / "indexes" / (ai["id"].str() + ".json");
    if (!ensure(ai["url"].str(), idx, ai["sha1"].str(), static_cast<long long>(ai["size"].num(-1)), job, err)) return false;
    Json aj;
    if (!read_text(idx, text) || !json_parse(text, aj, &err)) {
        err = "Asset dizini okunamadi";
        return false;
    }
    for (const auto& [name, o] : aj["objects"].o) {
        (void)name;
        const std::string h = o["hash"].str();
        if (h.size() != 40 || h.find_first_not_of("0123456789abcdef") != std::string::npos) continue;  // yalnızca SHA-1 adı
        items.push_back({kAssetBase + h.substr(0, 2) + "/" + h, h, static_cast<long long>(o["size"].num(-1)),
                         mc / "assets" / "objects" / h.substr(0, 2) / h});
    }
    job.stage("Oyun dosyalari indiriliyor: " + v.id);
    job.done = 0, job.total = static_cast<int>(items.size());
    if (!fetch_all(items, job, err)) return false;
    // v7.2: 1.7.2 öncesi sanal asset dizini: nesneler adlarıyla assets/virtual/<id>/ altına (oyun --assetsDir ile okur),
    // 1.6 öncesi (map_to_resources) ayrıca oyun klasöründeki resources/ altına.
    if (assets_virtual(aj)) {
        job.stage("Eski ses dosyalari hazirlaniyor: " + ai["id"].str());
        const fs::path virt = mc / "assets" / "virtual" / P(ai["id"].str());
        const bool toRes = aj["map_to_resources"].type == Json::Bool && aj["map_to_resources"].b && !gameDir.empty();
        std::error_code ec;
        for (const auto& [name, o] : aj["objects"].o) {
            const std::string h = o["hash"].str();
            if (h.size() != 40 || !safe_rel_path(name)) continue;
            const fs::path src = mc / "assets" / "objects" / h.substr(0, 2) / h;
            for (const fs::path& dst : {virt / P(name), toRes ? gameDir / "resources" / P(name) : fs::path()}) {
                if (dst.empty()) continue;
                if (fs::exists(dst, ec) && fs::file_size(dst, ec) == fs::file_size(src, ec)) continue;
                fs::create_directories(dst.parent_path(), ec);
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
            }
        }
    }
    return true;
}

#ifndef _WIN32
// v7.0 yedek yol: Mojang listesinde bu platform için Java yoksa Adoptium (Eclipse Temurin) JRE'si. Arşivin SHA-256'sı
// Adoptium API'sinin verdiği özetle doğrulanır, sistemin tar'ı ile <runtime>/<bileşen>/<platform>/<bileşen> altına açılır.
bool install_runtime_adoptium(const fs::path& mc, const std::string& component, Job& job, std::string& err) {
    const int feature = adoptium_feature(component);
    const std::string api = adoptium_api_url(feature, host_os(), host_arch());
    if (api.empty()) {
        err = "Bu platform icin Java bulunamadi: " + component;
        return false;
    }
    job.stage("Java calisma ortami (Adoptium " + std::to_string(feature) + ")");
    Json rel;
    if (!get_json(api, rel, err)) return false;
    const Json& pkg = rel.type == Json::Arr && !rel.a.empty() ? rel.a[0]["binary"]["package"] : Json();
    const std::string link = pkg["link"].str(), sum = pkg["checksum"].str();
    if (link.rfind("https://", 0) != 0 || sum.size() != 64) {
        err = "Adoptium yaniti eksik: " + component;
        return false;
    }
    const fs::path root = mc / "runtime" / component / runtime_platform() / component;
    const fs::path tgz = mc / "runtime" / (component + "-adoptium.tar.gz");
    std::error_code ec;
    fs::create_directories(root, ec);
    if (!http_download(link, tgz, "", err, &job.cancel)) return false;
    if (sha256_file(tgz) != sum) {
        fs::remove(tgz, ec);
        err = "Adoptium Java SHA-256 uyusmuyor";
        return false;
    }
    const std::string tar = find_in_path("tar").empty() ? std::string("/usr/bin/tar") : find_in_path("tar");
    ProcHandle h = 0;
    std::string e2;
    // --strip-components=1: arşivin tek üst klasörü (jdk-21...-jre) atılır. Mutlak / ".." yollar tar tarafından reddedilir.
    if (spawn_detached({tar, "-xzf", U(tgz), "-C", U(root), "--strip-components=1"}, root, data_file("runtime-tar.log"), e2,
                       false, &h) <= 0) {
        err = "tar baslatilamadi: " + e2;
        return false;
    }
    int code = 1;
    const bool waited = wait_process_for(h, 300000, code);
    fs::remove(tgz, ec);
    if (!waited || code != 0) {
        err = "Java arsivi acilamadi (tar " + std::to_string(code) + ")";
        return false;
    }
    if (runtime_java(mc, component).empty()) {
        err = "Java kuruldu ama bulunamadi: " + U(root);
        return false;
    }
    return true;
}
#endif

bool install_runtime(const fs::path& mc, const std::string& component, Job& job, std::string& err) {
    if (!runtime_java(mc, component).empty()) return true;
    job.stage("Java calisma ortami: " + component);
    Json all;
    if (!get_json(kRuntimeAll, all, err)) return false;
    const Json& list = all[runtime_platform()][component.c_str()];
    if (list.type != Json::Arr || list.a.empty()) {
#ifndef _WIN32
        if (!safe_name(component)) return err = "Gecersiz Java bileseni: " + component, false;
        return install_runtime_adoptium(mc, component, job, err);
#else
        err = "Bu platform icin Java bulunamadi: " + component;
        return false;
#endif
    }
    Json man;
    if (!get_json(list.a[0]["manifest"]["url"].str(), man, err)) return false;
    const fs::path root = mc / "runtime" / component / runtime_platform() / component;
    std::vector<Item> items;
    std::error_code ec;
    if (!safe_name(component)) return err = "Gecersiz Java bileseni: " + component, false;
    for (const auto& [path, f] : man["files"].o) {
        if (!safe_rel_path(path)) return err = "Gecersiz Java dosya yolu: " + path, false;  // v6.2: runtime dışına yazılmaz
        const std::string type = f["type"].str();
        if (type == "directory") {
            fs::create_directories(root / P(path), ec);
        } else if (type == "file") {
            const Json& raw = f["downloads"]["raw"];
            items.push_back({raw["url"].str(), raw["sha1"].str(), static_cast<long long>(raw["size"].num(-1)), root / P(path),
                             f["executable"].type == Json::Bool && f["executable"].b});
        }
    }
    job.done = 0, job.total = static_cast<int>(items.size());
    if (!fetch_all(items, job, err)) return false;
#ifndef _WIN32
    for (const auto& [path, f] : man["files"].o)
        if (f["type"].str() == "link" && link_target_ok(root, path, f["target"].str()))
            fs::create_symlink(f["target"].str(), root / path, ec);
#endif
    if (runtime_java(mc, component).empty()) {
        err = "Java kuruldu ama bulunamadi: " + U(root);
        return false;
    }
    return true;
}

// Fabric/Quilt profil JSON'u: kimliği sabit profile_id yapılır, inheritsFrom vanilla sürümde kalır.
bool install_loader(const fs::path& mc, const std::string& ver, const std::string& loader, Job& job, std::string& err) {
    const std::string meta = loader_meta_url(loader, ver);
    const bool lf = meta.find("legacyfabric") != std::string::npos;
    const std::string name = loader == "quilt" ? "Quilt" : lf ? "Legacy Fabric" : "Fabric";
    job.stage(name + " yukleyicisi: " + ver);
    Json lv;
    if (!get_json(meta + ver, lv, err)) return false;
    std::string loaderVer;
    for (const Json& e : lv.a) {
        const Json& l = e["loader"];
        const std::string v = l["version"].str();
        const bool stable = l["stable"].type == Json::Bool ? l["stable"].b : v.find("beta") == std::string::npos;
        if (stable && !v.empty()) {
            loaderVer = v;
            break;
        }
    }
    if (loaderVer.empty() && !lv.a.empty()) loaderVer = lv.a.front()["loader"]["version"].str();
    if (loaderVer.empty()) {
        err = std::string(loader) + " bu surumu desteklemiyor: " + ver;
        return false;
    }
    HttpResult r = http_get(meta + ver + "/" + loaderVer + "/profile/json");
    Json pj;
    if (!r.ok() || !json_parse(r.body, pj, &err)) {
        if (err.empty()) err = r.err;
        return false;
    }
    std::vector<Item> items;
    for (const Json& lib : pj["libraries"].a) {
        // v7.2: Legacy Fabric LWJGL yerel paketi (lwjgl-platform) yalnız sınıflandırıcılı jar olarak var.
        const std::string cls = native_classifier(lib, host_os());
        const std::string rel = maven_path(lib["name"].str() + (cls.empty() ? "" : ":" + cls));
        std::string base = lib["url"].str(loader_default_maven(loader, ver));
        if (!base.empty() && base.back() != '/') base += '/';
        if (rel.empty()) continue;
        if (!safe_rel_path(rel) || !url_allowed(base, false)) return err = "Gecersiz yukleyici kutuphanesi: " + base + rel, false;
        items.push_back({base + rel, lib["sha1"].str(), static_cast<long long>(lib["size"].num(-1)), mc / "libraries" / P(rel)});
    }
    job.done = 0, job.total = static_cast<int>(items.size());
    if (!fetch_all(items, job, err)) return false;
    // Kimliği değiştir: profil JSON'u ham metinde "id" alanıyla başlar; yeniden yazmak yerine alanı değiştiriyoruz.
    const std::string id = profile_id(loader, ver);
    std::string text = r.body;
    const std::string oldId = "\"" + pj["id"].str() + "\"";
    const std::size_t at = text.find(oldId);
    if (at != std::string::npos) text.replace(at, oldId.size(), "\"" + json_escape(id) + "\"");
    if (!write_text(mc / "versions" / id / (id + ".json"), text)) {
        err = "Profil yazilamadi: " + id;
        return false;
    }
    job.log(name + " " + loaderVer + " kuruldu (" + id + ")");
    return true;
}

} // namespace

int version_cmp(const std::string& a, const std::string& b) {
    std::size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        long x = 0, y = 0;
        while (i < a.size() && a[i] != '.') x = std::isdigit(static_cast<unsigned char>(a[i])) ? x * 10 + (a[i] - '0') : x, ++i;
        while (j < b.size() && b[j] != '.') y = std::isdigit(static_cast<unsigned char>(b[j])) ? y * 10 + (b[j] - '0') : y, ++j;
        if (x != y) return x < y ? -1 : 1;
        ++i, ++j;
    }
    return 0;
}

void versions_from_manifest(const Json& m, std::vector<McVersion>& out) {
    out.clear();
    for (const Json& v : m["versions"].a) {
        const std::string id = v["id"].str(), type = v["type"].str("release");
        if (id.empty() || id == kHomeMc) continue;
        out.push_back({id, v["url"].str(), v["sha1"].str(), type});
    }
}

bool versions_fetch(std::vector<McVersion>& out, std::string& err) {
    Json m;
    if (!get_json(kManifest, m, err)) return false;
    versions_from_manifest(m, out);
    return true;
}

bool mc_is_release(const McVersion& v) { return v.type == "release"; }

std::vector<const McVersion*> versions_filter(const std::vector<McVersion>& all, bool snapshots, bool old,
                                              const std::string& query, bool oldestFirst) {
    std::string q;
    for (char ch : query)
        if (ch != ' ') q += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    std::vector<const McVersion*> out;
    for (const auto& v : all) {
        const bool isOld = v.type == "old_beta" || v.type == "old_alpha";
        if (!mc_is_release(v) && !(isOld ? old : snapshots)) continue;
        if (!q.empty()) {
            std::string id = v.id;
            for (auto& ch : id) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (id.find(q) == std::string::npos) continue;
        }
        out.push_back(&v);
    }
    if (oldestFirst) std::reverse(out.begin(), out.end());  // Mojang listesi en yeniden eskiye
    return out;
}

bool legacy_fabric_version(const std::string& mc) {
    static const char* const k[] = {"1.3.1", "1.3.2", "1.4.2", "1.4.4", "1.4.5", "1.4.6", "1.4.7", "1.5.1", "1.5.2", "1.6.1", "1.6.2", "1.6.4", "1.7.2", "1.7.3", "1.7.4", "1.7.5", "1.7.6", "1.7.7", "1.7.8", "1.7.9", "1.7.10", "1.8", "1.8.1", "1.8.2", "1.8.3", "1.8.4", "1.8.5", "1.8.6", "1.8.7", "1.8.8", "1.8.9", "1.9.4", "1.10.2", "1.11.2", "1.12.2", "1.13.2"};
    for (const char* v : k)
        if (mc == v) return true;
    return false;
}

bool fabric_possible(const std::string& mc, const std::string& type) {
    if (type == "snapshot") return true;  // bazı snapshot'larda var; meta sunucusu söyler
    return type == "release" && (version_cmp(mc, kMinFabricMc) >= 0 || legacy_fabric_version(mc));
}

bool quilt_possible(const std::string& mc, const std::string& type) {
    return (type == "snapshot" || type == "release") && version_cmp(mc, kMinFabricMc) >= 0;
}

namespace {
bool uses_legacy_fabric(const std::string& loader, const std::string& mc) {
    return normalize_loader(loader) == "fabric" && version_cmp(mc, kMinFabricMc) < 0 && legacy_fabric_version(mc);
}
} // namespace

std::string loader_meta_url(const std::string& loader, const std::string& mc) {
    if (normalize_loader(loader) == "quilt") return "https://meta.quiltmc.org/v3/versions/loader/";
    if (uses_legacy_fabric(loader, mc)) return "https://meta.legacyfabric.net/v2/versions/loader/";
    return "https://meta.fabricmc.net/v2/versions/loader/";
}

std::string loader_default_maven(const std::string& loader, const std::string& mc) {
    if (uses_legacy_fabric(loader, mc)) return "https://maven.legacyfabric.net/";
    return "https://maven.fabricmc.net/";
}

std::string modrinth_loaders(const std::string& loader, const std::string& mc) {
    if (normalize_loader(loader) == "quilt") return "[\"quilt\",\"fabric\"]";
    if (loader_is_forge(loader)) return "[\"" + loader + "\"]";  // v7.4
    if (uses_legacy_fabric(loader, mc)) return "[\"legacy-fabric\"]";
    return "[\"fabric\"]";
}

std::string normalize_loader(const std::string& l) {
    return l == "quilt" || l == "vanilla" || l == "forge" || l == "neoforge" ? l : "fabric";
}
bool loader_is_forge(const std::string& l) { return l == "forge" || l == "neoforge"; }
bool forge_possible(const std::string& mc, const std::string& type) {
    return (type.empty() || type == "release") && version_cmp(mc, "1.12.2") >= 0;
}
bool neoforge_possible(const std::string& mc, const std::string& type) {
    return (type.empty() || type == "release") && version_cmp(mc, "1.20.2") >= 0;
}
namespace {
ForgeInstallFn g_forgeInstall = nullptr;
}
void set_forge_installer(ForgeInstallFn fn) { g_forgeInstall = fn; }

EngineTier engine_tier(const std::string& id) {
    // Mod tarafındaki Adapters.forVersion ile aynı tutulmalı. Ön sürüm ekleri ("-rc1", "-pre2") yok sayılır.
    const std::string mc = id.substr(0, id.find_first_of("-+ "));
    if (mc.empty() || mc.find_first_not_of("0123456789.") != std::string::npos) return EngineTier::None;  // 25w14a, b1.7.3
    if (mc == "1.21.4" || mc == "1.21.7" || mc == "1.21.8" || mc == "1.21.11" || mc == "26.4" || mc.rfind("26.4.", 0) == 0)
        return EngineTier::Full;
    if (version_cmp(mc, kMinFabricMc) >= 0 || legacy_fabric_version(mc)) return EngineTier::Lite;
    return EngineTier::None;
}

bool engine_supports(const std::string& mc) { return engine_tier(mc) != EngineTier::None; }
bool engine_full(const std::string& mc) { return engine_tier(mc) == EngineTier::Full; }

std::string engine_java_component(const std::string& mc, const std::string& loader, const std::string& component) {
    if (normalize_loader(loader) == "vanilla" || loader_is_forge(loader) || !engine_supports(mc)) return component;
    const int have = adoptium_feature(component);
    return have != 0 && have < 21 ? "java-runtime-delta" : component;
}

std::string native_classifier(const Json& lib, HostOs os) {
    const Json& n = lib["natives"];
    if (n.type != Json::Obj) return {};
    std::string c = n[mojang_os_name(os)].str();
    const std::size_t at = c.find("${arch}");
    if (at != std::string::npos) c.replace(at, 7, "64");
    return c;
}

bool assets_virtual(const Json& idx) {
    auto on = [&](const char* k) { return idx[k].type == Json::Bool && idx[k].b; };
    return on("virtual") || on("map_to_resources");
}

bool uses_lwjgl2(const Json& vj) {
    for (const Json& lib : vj["libraries"].a)
        if (lib["name"].str().rfind("org.lwjgl.lwjgl:lwjgl:2.", 0) == 0) return true;
    return false;
}

std::string profile_id(const std::string& loader, const std::string& mc) {
    return "ppl-" + normalize_loader(loader) + "-" + mc;
}

bool version_install(const fs::path& mcDir, const std::string& mc, const std::string& loader, Job& job, std::string& err,
                     const fs::path& gameDir, const std::string& loaderVer) {
    std::vector<McVersion> list;
    if (!versions_fetch(list, err)) return false;
    const McVersion* v = nullptr;
    for (const auto& x : list)
        if (x.id == mc) v = &x;
    if (!v) {
        err = "Surum listede yok: " + mc;
        return false;
    }
    const std::string ld = normalize_loader(loader);
    if (ld == "forge" && !forge_possible(mc, v->type)) return err = "PPL Forge'u 1.12.2 ve sonrasında kurar: " + mc, false;
    if (ld == "neoforge" && !neoforge_possible(mc, v->type)) return err = "NeoForge 1.20.2 ve sonrasında var: " + mc, false;
    if (ld != "vanilla" && !loader_is_forge(ld) && !(ld == "quilt" ? quilt_possible(mc, v->type) : fabric_possible(mc, v->type))) {
        err = std::string(ld == "quilt" ? "Quilt" : "Fabric") + " bu surumu desteklemiyor: " + mc + " (Saf secin)";
        return false;
    }
    Json vj;
    if (!install_vanilla(mcDir, *v, job, vj, err, gameDir)) return false;
    // Mojang eski sürümlere de javaVersion ekledi (1.16.5 ve öncesi: jre-legacy = Java 8).
    if (!install_runtime(mcDir, vj["javaVersion"]["component"].str("java-runtime-delta"), job, err)) return false;
    // v7.2: HybridEngine'li profil Java 21 ister (1.20.4 ve öncesi Mojang'a göre 8/16/17 kullanır).
    const std::string heJava = engine_java_component(mc, ld, vj["javaVersion"]["component"].str("java-runtime-delta"));
    if (heJava != vj["javaVersion"]["component"].str("java-runtime-delta") && !install_runtime(mcDir, heJava, job, err)) return false;
    const std::string id = profile_id(ld, mc);
    if (ld == "vanilla") {
        // İnce profil: her şey Mojang sürümünden miras; kendi klasörü (natives, mods) ve sabit kimliği olur.
        const std::string text = "{\n  \"id\": \"" + json_escape(id) + "\",\n  \"inheritsFrom\": \"" + json_escape(mc) +
                                 "\",\n  \"type\": \"" + json_escape(v->type) + "\"\n}\n";
        if (!write_text(mcDir / "versions" / id / (id + ".json"), text)) return err = "Profil yazilamadi: " + id, false;
        job.log("Saf Minecraft " + mc + " kuruldu (" + id + ", HybridEngine'siz)");
    } else if (loader_is_forge(ld)) {  // v7.4: resmi kurucu başsız çalışır (loader_forge.cpp)
        if (!g_forgeInstall) return err = "Forge/NeoForge kurucusu bu derlemede yok", false;
        if (!g_forgeInstall(mcDir, mc, ld, loaderVer, vj["javaVersion"]["component"].str("java-runtime-delta"), job, err)) return false;
    } else if (!install_loader(mcDir, mc, ld, job, err)) {
        return false;
    }
    std::error_code ec;
    fs::create_directories(mcDir / "versions" / id / "mods", ec);
    return true;
}

const char* mojang_runtime_platform(HostOs os, const std::string& arch) {
    if (os == HostOs::Windows) return "windows-x64";
    if (os == HostOs::MacOS) return arch == "arm64" ? "mac-os-arm64" : "mac-os";
    return "linux";
}

int adoptium_feature(const std::string& component) {
    if (component == "java-runtime-delta") return 21;
    if (component == "java-runtime-gamma" || component == "java-runtime-gamma-snapshot" || component == "java-runtime-beta")
        return 17;
    if (component == "java-runtime-alpha") return 16;
    if (component == "java-runtime-epsilon") return 25;
    if (component == "jre-legacy") return 8;  // v7.2: 1.16.5 ve öncesi
    return 0;
}

std::string adoptium_api_url(int feature, HostOs os, const std::string& arch) {
    if (feature <= 0 || os == HostOs::Windows) return {};
    const char* a = arch == "arm64" ? "aarch64" : arch == "x86_64" ? "x64" : nullptr;
    if (!a) return {};
    return "https://api.adoptium.net/v3/assets/latest/" + std::to_string(feature) + "/hotspot?architecture=" + a +
           "&image_type=jre&os=" + (os == HostOs::MacOS ? "mac" : "linux") + "&vendor=eclipse";
}

std::string runtime_java(const fs::path& mcDir, const std::string& component) {
    const char* exe = is_windows() ? "javaw.exe" : "java";
    std::error_code ec;
    if (is_macos()) {
        // Mojang mac paketi: jre.bundle/Contents/Home; Adoptium arşivi (üst klasör atılınca): Contents/Home.
        const fs::path root = mcDir / "runtime" / P(component) / runtime_platform() / P(component);
        for (const fs::path& p : {root / "jre.bundle" / "Contents" / "Home" / "bin" / "java",
                                  root / "Contents" / "Home" / "bin" / "java", root / "bin" / "java"})
            if (fs::exists(p, ec)) return U(p);
        return {};
    }
    // Resmi launcher Türkçe yerel ayarda klasörü noktasız ı ile ("w" U+0131 "ndows") adlandırabiliyor.
    const char* const plats[] = {runtime_platform(), "windows", "w\xC4\xB1ndows"};
    for (int i = 0; i < (is_windows() ? 3 : 1); ++i) {
        const fs::path p = mcDir / "runtime" / P(component) / P(plats[i]) / P(component) / "bin" / exe;
        if (fs::exists(p, ec)) return U(p);
    }
    return {};
}

} // namespace hl

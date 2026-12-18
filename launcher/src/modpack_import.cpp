// modpack_import.cpp — bkz. modpack_import.h
#include "modpack_import.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <mutex>
#include <set>
#include <thread>

#include "json.h"
#include "secure.h"
#include "sha256.h"
#include "sha512.h"
#include "zipread.h"

namespace hl {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool starts(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool ends(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
bool hexlen(const std::string& s, std::size_t n) {
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
}

std::string imp_host(const std::string& url) {
    if (!starts(url, "https://")) return "";
    const std::size_t s = 8, e = url.find_first_of("/?#", s);
    std::string h = lower(url.substr(s, e == std::string::npos ? std::string::npos : e - s));
    if (h.find('@') != std::string::npos) return "";  // kullanıcı bilgisi yok
    if (const std::size_t c = h.find(':'); c != std::string::npos) h = h.substr(0, c);
    return h;
}

// mrpack hedef yolu: göreli, güvenli, oyun klasörüne yazılacak yerler.
bool safe_game_path(const std::string& p) {
    if (!zip_safe_name(p)) return false;
    const std::string l = lower(p);
    // Çalıştırılabilir/komut dosyaları oyun klasörüne gelmez (paket içinde olmaları gerekmez).
    for (const char* ext : {".exe", ".bat", ".cmd", ".ps1", ".sh", ".vbs", ".dll", ".so", ".dylib", ".scr", ".lnk", ".command"})
        if (ends(l, ext)) return false;
    return true;
}

std::string first_component_version(const Json& comps, const char* uid) {
    for (const Json& c : comps.a)
        if (c["uid"].str() == uid) return c["version"].str(c["cachedVersion"].str());
    return "";
}

} // namespace

const char* cf_builtin_key() {
#ifdef PPL_CF_API_KEY
    return PPL_CF_API_KEY;
#else
    return "";
#endif
}

std::string neoforge_mc_of(const std::string& v) {
    std::vector<std::string> parts;
    std::size_t s = 0;
    const std::string core = v.substr(0, v.find('-'));
    while (s <= core.size()) {
        const std::size_t e = std::min(core.find('.', s), core.size());
        parts.push_back(core.substr(s, e - s));
        s = e + 1;
    }
    if (parts.size() < 3 || parts[0].empty()) return "";
    const int major = std::atoi(parts[0].c_str());
    if (major >= 25) {  // 26.1.0.5 -> 26.1 ; 26.1.2.3 -> 26.1.2
        if (parts.size() < 4) return parts[0] + "." + parts[1];
        return parts[2] == "0" ? parts[0] + "." + parts[1] : parts[0] + "." + parts[1] + "." + parts[2];
    }
    return parts[1] == "0" ? "1." + parts[0] : "1." + parts[0] + "." + parts[1];
}

bool import_parse_loader_id(const std::string& id, std::string& loader, std::string& ver) {
    const std::string l = lower(id);
    for (const char* k : {"neoforge", "forge", "fabric", "quilt"}) {
        const std::string p = std::string(k) + "-";
        if (starts(l, p)) {
            loader = k, ver = id.substr(p.size());
            return !ver.empty();
        }
    }
    return false;
}

void import_parse_version_id(const std::string& id, std::string& mc, std::string& loader, std::string& ver) {
    mc.clear(), loader = "vanilla", ver.clear();
    const std::string l = lower(id);
    auto tail_after_last_dash = [&](const std::string& s) { return s.substr(s.rfind('-') + 1); };
    if (starts(l, "fabric-loader-") || starts(l, "quilt-loader-")) {  // fabric-loader-0.16.10-1.21.4
        loader = starts(l, "fabric") ? "fabric" : "quilt";
        const std::string rest = id.substr(loader == "fabric" ? 14 : 13);
        const std::size_t d = rest.find('-');
        if (d != std::string::npos) ver = rest.substr(0, d), mc = rest.substr(d + 1);
        return;
    }
    if (starts(l, "neoforge-")) {
        loader = "neoforge", ver = id.substr(9), mc = neoforge_mc_of(ver);
        return;
    }
    if (const std::size_t f = l.find("-forge-"); f != std::string::npos) {  // 1.20.1-forge-47.2.0
        loader = "forge", mc = id.substr(0, f), ver = id.substr(f + 7);
        return;
    }
    if (const std::size_t f = l.find("-forge"); f != std::string::npos) {  // 1.12.2-forge1.12.2-14.23.5.2859
        loader = "forge", mc = id.substr(0, f), ver = tail_after_last_dash(id);
        return;
    }
    mc = id;
}

bool import_mrpack_url_ok(const std::string& url) {
    const std::string h = imp_host(url);
    return h == "cdn.modrinth.com" || h == "github.com" || h == "raw.githubusercontent.com" || h == "gitlab.com";
}

bool import_parse_mrpack(const std::string& text, ImportPlan& out, std::string& err) {
    Json j;
    if (!json_parse(text, j, &err)) return err = "modrinth.index.json okunamadı: " + err, false;
    if (j["formatVersion"].num() != 1) return err = "desteklenmeyen mrpack sürümü", false;
    if (j["game"].str("minecraft") != "minecraft") return err = "Minecraft paketi değil", false;
    out.kind = "mrpack";
    out.name = j["name"].str("Modpack");
    out.packVersion = j["versionId"].str();
    const Json& d = j["dependencies"];
    out.mc = d["minecraft"].str();
    if (out.mc.empty()) return err = "pakette Minecraft sürümü yok", false;
    out.loader = "vanilla";
    if (d.has("neoforge")) out.loader = "neoforge", out.loaderVer = d["neoforge"].str();
    else if (d.has("forge")) out.loader = "forge", out.loaderVer = d["forge"].str();
    else if (d.has("quilt-loader")) out.loader = "quilt", out.loaderVer = d["quilt-loader"].str();
    else if (d.has("fabric-loader")) out.loader = "fabric", out.loaderVer = d["fabric-loader"].str();
    for (const Json& f : j["files"].a) {
        ImportFile x;
        x.path = f["path"].str();
        const std::string client = f["env"]["client"].str("required");
        if (client == "unsupported") continue;
        x.optional = client == "optional";
        if (!safe_game_path(x.path)) {
            out.warnings.push_back("Güvensiz dosya yolu atlandı: " + x.path);
            continue;
        }
        x.sha1 = lower(f["hashes"]["sha1"].str());
        x.sha512 = lower(f["hashes"]["sha512"].str());
        if (!hexlen(x.sha1, 40) || !hexlen(x.sha512, 128)) {
            out.warnings.push_back("Özeti eksik dosya atlandı: " + x.path);
            continue;
        }
        x.size = static_cast<long long>(f["fileSize"].num());
        for (const Json& u : f["downloads"].a)
            if (import_mrpack_url_ok(u.str())) x.urls.push_back(u.str());
        if (x.urls.empty()) {
            out.warnings.push_back("İzin verilmeyen adres, atlandı: " + x.path);
            continue;
        }
        out.files.push_back(std::move(x));
    }
    out.overridesDir = "overrides";
    return true;
}

bool import_parse_cf_manifest(const std::string& text, ImportPlan& out, std::string& err) {
    Json j;
    if (!json_parse(text, j, &err)) return err = "manifest.json okunamadı: " + err, false;
    if (j["manifestType"].str() != "minecraftModpack") return err = "CurseForge modpack manifesti değil", false;
    out.kind = "curseforge";
    out.name = j["name"].str("CurseForge Modpack");
    out.packVersion = j["version"].str();
    out.mc = j["minecraft"]["version"].str();
    if (out.mc.empty()) return err = "pakette Minecraft sürümü yok", false;
    out.loader = "vanilla";
    const Json& ls = j["minecraft"]["modLoaders"];
    for (const Json& l : ls.a) {
        std::string ld, v;
        if (!import_parse_loader_id(l["id"].str(), ld, v)) continue;
        if (out.loader == "vanilla" || (l["primary"].type == Json::Bool && l["primary"].b)) out.loader = ld, out.loaderVer = v;
    }
    for (const Json& f : j["files"].a) {
        ImportFile x;
        x.cfProject = static_cast<long long>(f["projectID"].num());
        x.cfFile = static_cast<long long>(f["fileID"].num());
        if (x.cfProject <= 0 || x.cfFile <= 0) continue;
        x.optional = f["required"].type == Json::Bool && !f["required"].b;
        out.files.push_back(x);
    }
    out.overridesDir = j["overrides"].str("overrides");
    if (!zip_safe_name(out.overridesDir)) out.overridesDir = "overrides";
    return true;
}

bool import_parse_prism(const std::string& cfg, const std::string& pack, ImportPlan& out, std::string& err) {
    out.kind = "prism";
    std::size_t s = 0;
    while (s < cfg.size()) {
        std::size_t e = cfg.find('\n', s);
        if (e == std::string::npos) e = cfg.size();
        std::string line = cfg.substr(s, e - s);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (starts(line, "name=")) out.name = line.substr(5);
        s = e + 1;
    }
    Json j;
    if (!json_parse(pack, j, &err)) return err = "mmc-pack.json okunamadı: " + err, false;
    const Json& c = j["components"];
    out.mc = first_component_version(c, "net.minecraft");
    if (out.mc.empty()) return err = "instance'ta Minecraft sürümü yok", false;
    struct {
        const char* uid;
        const char* loader;
    } const map[] = {{"net.neoforged", "neoforge"}, {"net.minecraftforge", "forge"}, {"org.quiltmc.quilt-loader", "quilt"},
                     {"net.fabricmc.fabric-loader", "fabric"}};
    out.loader = "vanilla";
    for (const auto& m : map) {
        const std::string v = first_component_version(c, m.uid);
        if (!v.empty()) {
            out.loader = m.loader, out.loaderVer = v;
            break;
        }
    }
    if (out.name.empty()) out.name = "Prism";
    return true;
}

bool import_parse_cf_instance(const std::string& text, ImportPlan& out, std::string& err) {
    Json j;
    if (!json_parse(text, j, &err)) return err = "minecraftinstance.json okunamadı: " + err, false;
    out.kind = "curseforge-app";
    out.name = j["name"].str("CurseForge");
    out.mc = j["gameVersion"].str(j["baseModLoader"]["minecraftVersion"].str());
    if (out.mc.empty()) return err = "instance'ta Minecraft sürümü yok", false;
    std::string ld, v;
    out.loader = "vanilla";
    if (import_parse_loader_id(j["baseModLoader"]["name"].str(), ld, v)) out.loader = ld, out.loaderVer = v;
    return true;
}

bool import_inspect_zip(const ZipReader& z, ImportPlan& out, std::string& err) {
    std::string text;
    if (z.has("modrinth.index.json")) {
        if (!z.read("modrinth.index.json", text, 32u << 20)) return err = "modrinth.index.json açılamadı", false;
        return import_parse_mrpack(text, out, err);
    }
    if (z.has("manifest.json")) {
        if (!z.read("manifest.json", text, 32u << 20)) return err = "manifest.json açılamadı", false;
        return import_parse_cf_manifest(text, out, err);
    }
    // Prism dışa aktarımı: kökte ya da tek klasörün içinde instance.cfg + mmc-pack.json
    for (const std::string& n : z.names()) {
        if (!ends(n, "mmc-pack.json")) continue;
        const std::string root = n.substr(0, n.size() - 13);
        if (std::count(root.begin(), root.end(), '/') > 1 || !z.has(root + "instance.cfg")) continue;
        std::string cfg;
        if (!z.read(root + "instance.cfg", cfg, 1u << 20) || !z.read(n, text, 4u << 20)) return err = "instance dosyaları açılamadı", false;
        if (!import_parse_prism(cfg, text, out, err)) return false;
        out.kind = "prism-zip";
        out.zipRoot = root;
        const std::vector<std::string> all = z.names();
        const bool plain = std::any_of(all.begin(), all.end(), [&](const std::string& x) { return starts(x, root + "minecraft/"); });
        out.overridesDir = root + (plain ? "minecraft" : ".minecraft");
        return true;
    }
    return err = "tanınmayan paket: modrinth.index.json, manifest.json ya da Prism instance'ı yok", false;
}

bool import_inspect_file(const fs::path& file, ImportPlan& out, std::string& err) {
    ZipReader z;
    if (!z.open_file(file, err)) return false;
    return import_inspect_zip(z, out, err);
}

std::string import_sniff_folder(const ZipReader& z) {
    if (z.has("fabric.mod.json") || z.has("quilt.mod.json") || z.has("META-INF/mods.toml") || z.has("META-INF/neoforge.mods.toml") ||
        z.has("mcmod.info"))
        return "mods";
    bool shaders = false, classes = false;
    for (const std::string& n : z.names()) {
        if (starts(n, "shaders/")) shaders = true;
        if (ends(n, ".class")) classes = true;
    }
    if (classes) return "mods";
    if (shaders) return "shaderpacks";
    if (z.has("pack.mcmeta")) return "resourcepacks";
    return "";
}

// ---- Başka launcher'lar ----
std::vector<ImportSource> import_parse_official(const std::string& text, const fs::path& mcDir) {
    std::vector<ImportSource> v;
    Json j;
    if (!json_parse(text, j)) return v;
    for (const auto& [key, p] : j["profiles"].o) {
        const std::string type = p["type"].str("custom");
        const std::string ver = p["lastVersionId"].str();
        if (ver.empty() || ver == "latest-release" || ver == "latest-snapshot") continue;
        ImportSource s;
        s.kind = "official";
        s.name = p["name"].str(key);
        import_parse_version_id(ver, s.mc, s.loader, s.loaderVer);
        const std::string gd = p["gameDir"].str();
        s.gameDir = gd.empty() ? mcDir : P(gd);
        s.dir = s.gameDir;
        // Varsayılan oyun klasörlü saf profiller taşınacak bir şey içermez.
        if (gd.empty() && s.loader == "vanilla") continue;
        if (type == "latest-release" || type == "latest-snapshot") continue;
        if (s.name.empty()) s.name = ver;
        v.push_back(s);
    }
    return v;
}

std::vector<ImportSource> import_find_sources(const fs::path& mcDir, HostOs os, std::string (*env)(const char*)) {
    std::vector<ImportSource> out;
    std::error_code ec;
    const std::string appdata = env("APPDATA"), home = env("HOME"), profile = env("USERPROFILE"), xdg = env("XDG_DATA_HOME");
    std::vector<fs::path> prism, cf, mr;
    if (os == HostOs::Windows) {
        if (!appdata.empty()) prism.push_back(P(appdata) / "PrismLauncher" / "instances"), mr.push_back(P(appdata) / "ModrinthApp" / "profiles"),
            mr.push_back(P(appdata) / "com.modrinth.theseus" / "profiles");
        if (!profile.empty()) cf.push_back(P(profile) / "curseforge" / "minecraft" / "Instances");
    } else if (os == HostOs::MacOS) {
        if (!home.empty()) {
            const fs::path as = P(home) / "Library" / "Application Support";
            prism.push_back(as / "PrismLauncher" / "instances");
            mr.push_back(as / "ModrinthApp" / "profiles"), mr.push_back(as / "com.modrinth.theseus" / "profiles");
            cf.push_back(P(home) / "Documents" / "curseforge" / "minecraft" / "Instances");
        }
    } else {
        const fs::path data = !xdg.empty() ? P(xdg) : (home.empty() ? fs::path() : P(home) / ".local" / "share");
        if (!data.empty()) {
            prism.push_back(data / "PrismLauncher" / "instances");
            mr.push_back(data / "ModrinthApp" / "profiles"), mr.push_back(data / "com.modrinth.theseus" / "profiles");
        }
        if (!home.empty())
            prism.push_back(P(home) / ".var" / "app" / "org.prismlauncher.PrismLauncher" / "data" / "PrismLauncher" / "instances");
    }
    for (const auto& root : prism)
        for (const auto& e : fs::directory_iterator(root, ec)) {
            std::string cfg, pack;
            if (!e.is_directory(ec) || !read_text(e.path() / "instance.cfg", cfg) || !read_text(e.path() / "mmc-pack.json", pack)) continue;
            ImportPlan p;
            std::string err;
            if (!import_parse_prism(cfg, pack, p, err)) continue;
            const fs::path g = fs::is_directory(e.path() / "minecraft", ec) ? e.path() / "minecraft" : e.path() / ".minecraft";
            out.push_back({"prism", p.name, p.mc, p.loader, p.loaderVer, e.path(), g});
        }
    for (const auto& root : cf)
        for (const auto& e : fs::directory_iterator(root, ec)) {
            std::string text;
            if (!e.is_directory(ec) || !read_text(e.path() / "minecraftinstance.json", text)) continue;
            ImportPlan p;
            std::string err;
            if (!import_parse_cf_instance(text, p, err)) continue;
            out.push_back({"curseforge-app", p.name, p.mc, p.loader, p.loaderVer, e.path(), e.path()});
        }
    for (const auto& root : mr)
        for (const auto& e : fs::directory_iterator(root, ec)) {
            if (!e.is_directory(ec) || !fs::is_directory(e.path() / "mods", ec)) continue;
            // Modrinth App sürüm bilgisini kendi veritabanında tutar: sürüm modlardan otomatik seçilir (mc boş).
            out.push_back({"modrinth-app", U(e.path().filename()), "", "", "", e.path(), e.path()});
        }
    std::string text;
    if (read_text(mcDir / "launcher_profiles.json", text))
        for (auto& s : import_parse_official(text, mcDir)) out.push_back(std::move(s));
    return out;
}

bool import_plan_from_source(const ImportSource& s, ImportPlan& out, std::string& err) {
    std::error_code ec;
    if (!fs::is_directory(s.gameDir, ec)) return err = "oyun klasörü yok: " + U(s.gameDir), false;
    out = ImportPlan{};
    out.kind = s.kind, out.name = s.name, out.mc = s.mc, out.loader = s.loader.empty() ? "fabric" : s.loader, out.loaderVer = s.loaderVer;
    out.sourceDir = s.gameDir;
    if (s.mc.empty()) out.warnings.push_back("Minecraft sürümü bilinmiyor: PPL modlara bakarak seçer.");
    return true;
}

// ---- CurseForge ----
bool import_resolve_cf(const ImportNet& net, ImportPlan& p, std::string& err) {
    if (p.kind != "curseforge") return true;
    std::vector<ImportFile*> need;
    for (auto& f : p.files)
        if (f.urls.empty()) need.push_back(&f);
    if (need.empty()) return true;
    const std::string key = !net.cfApiKey.empty() ? net.cfApiKey : std::string(cf_builtin_key());
    if (!key.empty() && net.post) {
        std::string ids;
        for (auto* f : need) ids += (ids.empty() ? "" : ",") + std::to_string(f->cfFile);
        const HttpResult r = net.post("https://api.curseforge.com/v1/mods/files", "{\"fileIds\":[" + ids + "]}",
                                      {"x-api-key: " + key, "Accept: application/json"});
        Json j;
        if (r.ok() && json_parse(r.body, j)) {
            for (const Json& d : j["data"].a) {
                const long long id = static_cast<long long>(d["id"].num());
                for (auto* f : need) {
                    if (f->cfFile != id) continue;
                    const std::string name = d["fileName"].str();
                    if (!zip_safe_name(name) || name.find('/') != std::string::npos) continue;
                    f->path = "mods/" + name;  // tür indirildikten sonra içerikten düzeltilir
                    f->size = static_cast<long long>(d["fileLength"].num());
                    for (const Json& h : d["hashes"].a)
                        if (h["algo"].num() == 1 && hexlen(lower(h["value"].str()), 40)) f->sha1 = lower(h["value"].str());
                    const std::string url = d["downloadUrl"].str();
                    if (!url.empty() && starts(url, "https://")) f->urls.push_back(url);
                }
            }
        } else {
            p.warnings.push_back("CurseForge API yanıt vermedi (" + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err) +
                                 "); herkese açık indirme yolu deneniyor.");
        }
    }
    for (auto* f : need) {
        if (f->path.empty()) f->path = "mods/cf-" + std::to_string(f->cfProject) + "-" + std::to_string(f->cfFile) + ".jar";
        // Herkese açık yönlendirme (API anahtarı gerekmez): mediafilez.forgecdn.net'e gider. Yazar dağıtıma
        // kapattıysa burada da başarısız olur ve dosya "elle indir" listesine düşer.
        f->urls.push_back("https://www.curseforge.com/api/v1/mods/" + std::to_string(f->cfProject) + "/files/" +
                          std::to_string(f->cfFile) + "/download");
    }
    (void)err;
    return true;
}

// ---- Çalıştırma ----
namespace {

bool route(const std::string& rel, const fs::path& modsDir, const fs::path& gameDir, fs::path& dst) {
    if (!safe_game_path(rel)) return false;
    const std::string l = lower(rel);
    if (starts(l, "mods/") && rel.find('/', 5) == std::string::npos && (ends(l, ".jar") || ends(l, ".jar.disabled")))
        dst = modsDir / P(rel.substr(5));
    else
        dst = gameDir / P(rel);
    return path_within(ends(l, ".jar") && starts(l, "mods/") && rel.find('/', 5) == std::string::npos ? modsDir : gameDir, dst);
}

bool copy_tree(const fs::path& from, const fs::path& to, int& n, std::string& err) {
    std::error_code ec;
    if (!fs::is_directory(from, ec)) return true;
    fs::create_directories(to, ec);
    for (auto it = fs::recursive_directory_iterator(from, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_symlink(ec)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;  // bağlar izlenmez (kaynak dışına çıkılmaz)
        }
        const fs::path rel = fs::relative(it->path(), from, ec);
        if (ec) continue;
        const fs::path dst = to / rel;
        if (it->is_directory(ec)) {
            fs::create_directories(dst, ec);
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        fs::create_directories(dst.parent_path(), ec);
        fs::copy_file(it->path(), dst, fs::copy_options::overwrite_existing, ec);
        if (ec) return err = "kopyalanamadı: " + U(it->path()) + " (" + ec.message() + ")", false;
        ++n;
    }
    return true;
}

} // namespace

bool import_run(const ImportNet& net, const ImportPlan& p, const fs::path& zipFile, const fs::path& modsDir, const fs::path& gameDir,
                const ImportOptions& o, Job* job, ImportResult& r, std::string& err) {
    std::error_code ec;
    fs::create_directories(modsDir, ec);
    fs::create_directories(gameDir, ec);
    if (ec) return err = "kategori klasörleri oluşturulamadı", false;

    // 1) Instance taşıma: dosyalar kopyalanır.
    if (!p.sourceDir.empty()) {
        if (job) job->stage("Modlar kopyalanıyor");
        for (const auto& e : fs::directory_iterator(p.sourceDir / "mods", ec)) {
            const std::string n = lower(U(e.path().filename()));
            if (!e.is_regular_file(ec) || e.is_symlink(ec) || !ends(n, ".jar")) continue;
            fs::copy_file(e.path(), modsDir / e.path().filename(), fs::copy_options::overwrite_existing, ec);
            if (ec) return err = "mod kopyalanamadı: " + U(e.path()), false;
            ++r.copied;
        }
        std::vector<std::string> dirs = {"config", "resourcepacks", "shaderpacks", "defaultconfigs", "kubejs", "screenshots"};
        if (o.copySaves) dirs.push_back("saves");
        for (const auto& d : dirs) {
            if (job) job->stage("Kopyalanıyor: " + d);
            if (job && job->cancel) return err = "iptal edildi", false;
            if (!copy_tree(p.sourceDir / d, gameDir / d, r.copied, err)) return false;
        }
        for (const char* f : {"options.txt", "servers.dat", "optionsof.txt", "optionsshaders.txt"}) {
            if (!fs::is_regular_file(p.sourceDir / f, ec)) continue;
            fs::copy_file(p.sourceDir / f, gameDir / f, fs::copy_options::overwrite_existing, ec);
            if (!ec) ++r.copied;
        }
        return true;
    }

    ZipReader z;
    if (!z.open_file(zipFile, err)) return false;

    // 2) İndirilecek dosyalar (en çok 4 paralel).
    std::vector<const ImportFile*> todo;
    for (const auto& f : p.files)
        if (!f.optional || o.includeOptional) todo.push_back(&f);
    if (job) job->stage("Dosyalar indiriliyor"), job->total = static_cast<int>(todo.size()), job->done = 0;
    std::atomic<std::size_t> next{0};
    std::atomic<bool> failed{false};
    std::mutex mu;
    const fs::path tmpDir = gameDir / ".ppl_import";
    fs::create_directories(tmpDir, ec);
    auto worker = [&] {
        for (;;) {
            const std::size_t i = next++;
            if (i >= todo.size() || failed || (job && job->cancel)) return;
            const ImportFile& f = *todo[i];
            const fs::path tmp = tmpDir / (std::to_string(i) + ".part");
            std::string e, used;
            bool ok = false;
            for (const auto& u : f.urls) {
                std::error_code rec;
                fs::remove(tmp, rec);
                if (net.download ? net.download(u, tmp, f.sha1, e) : http_download(u, tmp, f.sha1, e, job ? &job->cancel : nullptr)) {
                    ok = true;
                    break;
                }
            }
            std::string s256, s512;
            if (ok && !hash_file_256_512(tmp, s256, s512)) ok = false, e = "özet hesaplanamadı";
            if (ok && !f.sha512.empty() && s512 != f.sha512) ok = false, e = "SHA-512 uyuşmuyor";
            std::string rel = f.path;
            if (ok && f.cfFile > 0) {  // CF: dosyanın türü içeriğinden
                ZipReader fz;
                std::string ze;
                const std::string folder = fz.open_file(tmp, ze, 512ull << 20) ? import_sniff_folder(fz) : "";
                if (!folder.empty() && folder != "mods") {
                    std::string base = rel.substr(rel.rfind('/') + 1);
                    if (ends(lower(base), ".jar")) base = base.substr(0, base.size() - 4) + ".zip";  // paket .jar adıyla kalmasın
                    rel = folder + "/" + base;
                }
            }
            fs::path dst;
            if (ok && !route(rel, modsDir, gameDir, dst)) ok = false, e = "güvensiz hedef";
            if (ok) {
                std::error_code mec;
                fs::create_directories(dst.parent_path(), mec);
                fs::remove(dst, mec);
                fs::rename(tmp, dst, mec);
                if (mec) {
                    fs::copy_file(tmp, dst, fs::copy_options::overwrite_existing, mec);
                    fs::remove(tmp, mec);
                }
                if (mec) ok = false, e = "taşınamadı";
            }
            std::lock_guard<std::mutex> g(mu);
            if (job) ++job->done;
            if (ok) {
                ++r.downloaded;
                // Yalnızca yayıncının verdiği özetle doğrulanan jar'lar onaylı sayılır (VirusTotal sorusu atlanır).
                if (!f.sha1.empty() && ends(lower(rel), ".jar")) r.sha256s.push_back(s256);
            } else {
                std::error_code rec;
                fs::remove(tmp, rec);
                const std::string page = f.cfFile > 0 ? "https://www.curseforge.com/projects/" + std::to_string(f.cfProject)
                                                      : (f.urls.empty() ? "" : f.urls.front());
                r.manual.push_back(rel + " (" + e + ")" + (page.empty() ? "" : " — " + page));
                if (f.cfFile <= 0 && !f.optional) failed = true;  // mrpack: zorunlu dosya özetle gelmeli
            }
        }
    };
    std::vector<std::thread> pool;
    for (int t = 1; t < 4; ++t) pool.emplace_back(worker);
    worker();
    for (auto& t : pool) t.join();
    fs::remove_all(tmpDir, ec);
    if (job && job->cancel) return err = "iptal edildi", false;
    if (failed) return err = "zorunlu dosya indirilemedi: " + (r.manual.empty() ? std::string() : r.manual.back()), false;

    // 3) overrides/ (+ mrpack client-overrides/, sonra uygulanır ve öncekini ezer).
    if (job) job->stage("Paket dosyaları açılıyor");
    std::vector<std::string> prefixes = {p.overridesDir + "/"};
    if (p.kind == "mrpack") prefixes.push_back("client-overrides/");
    for (const auto& pre : prefixes)
        for (const std::string& n : z.names()) {
            if (!starts(n, pre) || n.size() == pre.size()) continue;
            const std::string rel = n.substr(pre.size());
            fs::path dst;
            if (!route(rel, modsDir, gameDir, dst)) {
                r.manual.push_back("atlandı (güvensiz yol): " + rel);
                continue;
            }
            std::string data;
            if (!z.read(n, data)) return err = "paket içinden okunamadı: " + n, false;
            fs::create_directories(dst.parent_path(), ec);
            if (!write_text(dst, data)) return err = "yazılamadı: " + U(dst), false;
            ++r.overrides;
        }
    return true;
}

} // namespace hl

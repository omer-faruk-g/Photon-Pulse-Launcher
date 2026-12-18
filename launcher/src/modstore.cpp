// modstore.cpp — v3.3 Modrinth mağaza ve güncelleyici (bkz. modstore.h).
#include "modstore.h"

#include <algorithm>
#include <cctype>
#include <deque>
#include <system_error>

#include "json.h"
#include "modscan.h"
#include "secure.h"
#include "sha512.h"

namespace hl {
namespace {

constexpr const char* kApi = "https://api.modrinth.com/v2/";
constexpr int kMaxInstalls = 24;  // tek kurulumda en çok dosya (bağımlılık zinciri dahil)

HttpResult do_get(const StoreNet& n, const std::string& url) { return n.get ? n.get(url) : http_get(url); }
HttpResult do_post(const StoreNet& n, const std::string& url, const std::string& body) {
    return n.post ? n.post(url, body) : http_post(url, body, "application/json");
}
bool do_download(const StoreNet& n, const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err,
                 const std::atomic<bool>* cancel) {
    if (n.download) return n.download(url, dst, sha1, err);
    NetPolicy pol;  // v6.2: yönlendirmeler dahil yalnızca *.modrinth.com
    pol.pinHost = "modrinth.com";
    pol.maxBytes = 512u << 20;
    return http_download(url, dst, sha1, err, cancel, &pol);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string http_err(const HttpResult& r) { return r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err; }

std::vector<std::string> str_list(const Json& a) {
    std::vector<std::string> out;
    for (const Json& v : a.a)
        if (v.type == Json::Str) out.push_back(v.s);
    return out;
}

bool has(const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); }

bool loader_ok(const std::vector<std::string>& loaders, const std::string& loader) {
    return has(loaders, loader) || (loader == "quilt" && has(loaders, "fabric"));
}

bool parse_version(const Json& v, StoreVersion& out) {
    out = StoreVersion{};
    out.id = v["id"].str();
    out.projectId = v["project_id"].str();
    out.number = v["version_number"].str();
    out.type = v["version_type"].str();
    out.gameVersions = str_list(v["game_versions"]);
    out.loaders = str_list(v["loaders"]);
    const Json* file = nullptr;
    for (const Json& f : v["files"].a)
        if (!file || (f["primary"].type == Json::Bool && f["primary"].b)) file = &f;
    if (!file) return false;
    out.file.url = (*file)["url"].str();
    out.file.name = (*file)["filename"].str();
    out.file.sha1 = lower((*file)["hashes"]["sha1"].str());
    out.file.sha512 = lower((*file)["hashes"]["sha512"].str());
    for (const Json& d : v["dependencies"].a)
        if (d["dependency_type"].str() == "required" && (!d["project_id"].str().empty() || !d["version_id"].str().empty()))
            out.deps.emplace_back(d["project_id"].str(), d["version_id"].str());
    return !out.id.empty() && !out.projectId.empty();
}

std::string hashes_body(const std::vector<std::string>& h, const std::string& extra) {
    std::string b = "{\"hashes\":[";
    for (std::size_t i = 0; i < h.size(); ++i) b += (i ? ",\"" : "\"") + h[i] + "\"";
    return b + "],\"algorithm\":\"sha512\"" + extra + "}";
}

std::vector<fs::path> jars_in(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file(ec) && lower(U(e.path().extension())) == ".jar") out.push_back(e.path());
    std::sort(out.begin(), out.end());
    return out;
}

// İndir -> SHA-512 doğrula -> hedefe taşı. Hedefte aynı özetli dosya varsa indirmez.
bool fetch_verified(const StoreNet& net, const fs::path& userDir, const StoreFile& f, Job* job, std::string& err) {
    if (!store_safe_file(f, err)) return false;
    const fs::path dst = userDir / P(f.name);
    std::string s256, s512;
    std::error_code ec;
    if (fs::exists(dst, ec) && hash_file_256_512(dst, s256, s512) && s512 == f.sha512) return true;
    const fs::path tmp = userDir / ".ppl_dl" / P(f.name);
    if (!do_download(net, f.url, tmp, f.sha1, err, job ? &job->cancel : nullptr)) return false;
    if (!hash_file_256_512(tmp, s256, s512) || s512 != f.sha512) {
        fs::remove(tmp, ec);
        return err = "SHA-512 uyuşmuyor: " + f.name, false;
    }
    if (fs::exists(dst, ec)) fs::remove(dst, ec);
    fs::rename(tmp, dst, ec);
    if (ec) return err = "taşınamadı: " + f.name + " (" + ec.message() + ")", false;
    return true;
}

bool fetch_project_versions(const StoreNet& net, const std::string& project, const std::string& mc,
                            const std::string& loader, StoreVersion& v, std::string& err) {
    const HttpResult r = do_get(net, store_versions_url(project, mc, loader));
    if (r.status == 404) return err = project + ": Modrinth'te bulunamadı", false;
    if (!r.ok()) return err = project + ": " + http_err(r), false;
    if (!store_pick_version(r.body, mc, loader, v, err)) return err = project + ": " + err, false;
    return true;
}

} // namespace

std::string store_loaders_json(const std::string& loader) {
    if (loader == "forge" || loader == "neoforge") return "[\"" + loader + "\"]";  // v7.4
    return loader == "quilt" ? "[\"quilt\",\"fabric\"]" : "[\"fabric\"]";
}

std::string store_search_url(const std::string& query, const std::string& mc, const std::string& loader, int offset) {
    std::string facets = "[[\"project_type:mod\"],[\"versions:" + mc + "\"],[\"categories:" + loader + "\"";
    if (loader == "quilt") facets += ",\"categories:fabric\"";
    facets += "]]";
    return std::string(kApi) + "search?query=" + url_encode(query) + "&facets=" + url_encode(facets) +
           "&limit=20&offset=" + std::to_string(std::max(0, offset)) + (query.empty() ? "&index=downloads" : "");
}

bool store_parse_search(const std::string& body, std::vector<StoreHit>& hits, int& total, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    if (j["hits"].type != Json::Arr) return err = "Modrinth yanıtında sonuç listesi yok", false;
    hits.clear();
    for (const Json& h : j["hits"].a) {
        StoreHit s;
        s.id = h["project_id"].str();
        s.slug = h["slug"].str();
        s.title = h["title"].str(s.slug);
        s.desc = h["description"].str();
        s.author = h["author"].str();
        s.downloads = static_cast<long long>(h["downloads"].num(0));
        if (!s.id.empty()) hits.push_back(std::move(s));
    }
    total = static_cast<int>(j["total_hits"].num(static_cast<double>(hits.size())));
    return true;
}

std::string store_versions_url(const std::string& project, const std::string& mc, const std::string& loader) {
    return std::string(kApi) + "project/" + url_encode(project) + "/version?loaders=" + url_encode(store_loaders_json(loader)) +
           "&game_versions=" + url_encode("[\"" + mc + "\"]");
}

bool store_pick_version(const std::string& body, const std::string& mc, const std::string& loader, StoreVersion& out,
                        std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    bool found = false;
    for (const Json& v : j.a) {
        StoreVersion s;
        if (!parse_version(v, s) || !has(s.gameVersions, mc) || !loader_ok(s.loaders, loader)) continue;
        if (!found || (out.type != "release" && s.type == "release")) out = s, found = true;
        if (out.type == "release") break;
    }
    if (!found) err = "Minecraft " + mc + " (" + loader + ") için uyumlu sürüm yok";
    return found;
}

bool store_safe_file(const StoreFile& f, std::string& err) {
    const std::string n = lower(f.name);
    if (!safe_name(f.name) || f.name.find("..") != std::string::npos || n.size() < 5 || n.compare(n.size() - 4, 4, ".jar") != 0)
        return err = "geçersiz dosya adı: " + f.name, false;
    if (f.url.rfind("https://cdn.modrinth.com/", 0) != 0) return err = "beklenmeyen indirme adresi: " + f.url, false;
    if (f.sha512.size() != 128 || f.sha1.size() != 40) return err = "Modrinth dosya özeti eksik: " + f.name, false;
    return true;
}

bool store_scan_installed(const StoreNet& net, const std::vector<fs::path>& dirs, StoreInstalled& out, std::string& err) {
    out = StoreInstalled{};
    std::vector<std::string> hashes;
    for (std::size_t i = 0; i < dirs.size(); ++i) {
        for (const auto& p : jars_in(dirs[i])) {
            std::string s256, s512;
            if (!hash_file_256_512(p, s256, s512)) continue;
            hashes.push_back(s512);
            if (i == 0) out.userJars[s512] = U(p.filename());
        }
        for (const auto& m : scan_mods(dirs[i]))
            if (m.scanErr.empty()) out.modIds.insert(m.provides.begin(), m.provides.end());
    }
    if (hashes.empty()) return true;
    const HttpResult r = do_post(net, std::string(kApi) + "version_files", hashes_body(hashes, ""));
    if (!r.ok()) return err = "Modrinth: " + http_err(r), false;
    Json j;
    if (!json_parse(r.body, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    for (const auto& kv : j.o)
        if (const std::string pid = kv.second["project_id"].str(); !pid.empty()) out.projects.insert(pid);
    return true;
}

bool store_install(const StoreNet& net, const fs::path& userDir, StoreInstalled& inst, const std::string& project,
                   const std::string& mc, const std::string& loader, Job* job, StoreInstallResult& res, std::string& err) {
    std::deque<std::pair<std::string, std::string>> queue{{project, ""}};  // (proje, sabit sürüm)
    std::set<std::string> seen;
    bool root = true;
    while (!queue.empty()) {
        if (job && job->cancel) return err = "iptal edildi", false;
        auto [pid, vid] = queue.front();
        queue.pop_front();
        StoreVersion v;
        if (!vid.empty()) {  // mod yazarının sabitlediği sürüm: uyumluysa o, değilse projenin uyumlu sürümü
            const HttpResult r = do_get(net, std::string(kApi) + "version/" + url_encode(vid));
            Json j;
            std::string perr;
            if (r.ok() && json_parse(r.body, j, &perr) && parse_version(j, v)) {
                if (pid.empty()) pid = v.projectId;
                if (!has(v.gameVersions, mc) || !loader_ok(v.loaders, loader)) v = StoreVersion{};
            } else {
                v = StoreVersion{};
            }
        }
        if (pid.empty() || seen.count(pid)) continue;
        seen.insert(pid);
        if (!root && inst.projects.count(pid)) continue;
        if (!root) {  // başka kaynaktan (ör. CurseForge, modpack) kurulmuş aynı mod: slug == mod kimliği
            const HttpResult pr = do_get(net, std::string(kApi) + "project/" + url_encode(pid));
            Json pj;
            std::string perr;
            if (pr.ok() && json_parse(pr.body, pj, &perr) && inst.modIds.count(pj["slug"].str())) {
                res.skipped.push_back(pj["slug"].str());
                continue;
            }
        }
        if (v.id.empty() && !fetch_project_versions(net, pid, mc, loader, v, err)) return false;
        if (root && inst.projects.count(v.projectId)) {
            res.skipped.push_back(v.file.name);  // proje zaten kurulu (yeni sürümü Güncellemeler'den)
        } else {
            if (job) job->stage("İndiriliyor: " + v.file.name);
            if (!fetch_verified(net, userDir, v.file, job, err)) return false;
            res.installed.push_back(v.file.name);
            inst.userJars[v.file.sha512] = v.file.name;
            if (job) job->log("Modrinth'ten kuruldu (SHA-512 doğrulandı): " + v.file.name);
        }
        inst.projects.insert(v.projectId);
        root = false;
        if (static_cast<int>(res.installed.size()) > kMaxInstalls) return err = "bağımlılık zinciri çok uzun", false;
        for (const auto& d : v.deps) queue.push_back(d);
    }
    return true;
}

bool store_check_updates(const StoreNet& net, const StoreInstalled& inst, const std::string& mc, const std::string& loader,
                         std::vector<StoreUpdate>& out, std::string& err) {
    out.clear();
    if (inst.userJars.empty()) return true;
    std::vector<std::string> hashes;
    for (const auto& kv : inst.userJars) hashes.push_back(kv.first);
    const std::string extra = ",\"loaders\":" + store_loaders_json(loader) + ",\"game_versions\":[\"" + mc + "\"]";
    const HttpResult r = do_post(net, std::string(kApi) + "version_files/update", hashes_body(hashes, extra));
    if (!r.ok()) return err = "Modrinth: " + http_err(r), false;
    Json j;
    if (!json_parse(r.body, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    for (const auto& kv : j.o) {
        const auto it = inst.userJars.find(lower(kv.first));
        if (it == inst.userJars.end()) continue;
        StoreUpdate u;
        if (!parse_version(kv.second, u.ver) || u.ver.file.sha512 == it->first || u.ver.file.sha512.empty()) continue;
        u.oldFile = it->second, u.oldSha512 = it->first;
        out.push_back(std::move(u));
    }
    std::sort(out.begin(), out.end(), [](const StoreUpdate& a, const StoreUpdate& b) { return a.oldFile < b.oldFile; });
    return true;
}

bool store_apply_update(const StoreNet& net, const fs::path& userDir, const StoreUpdate& u, std::string& err) {
    if (!safe_name(u.oldFile) || u.oldFile.find("..") != std::string::npos)
        return err = "geçersiz dosya adı: " + u.oldFile, false;
    // Önce yenisi iner ve doğrulanır; eski jar ancak sonra .ppl_old/ altına taşınır (indirme başarısızsa dokunulmaz).
    StoreFile f = u.ver.file;
    const bool sameName = f.name == u.oldFile;
    const fs::path old = userDir / P(u.oldFile), keep = userDir / ".ppl_old" / P(u.oldFile);
    std::error_code ec;
    fs::create_directories(keep.parent_path(), ec);
    if (sameName) {  // aynı dosya adı: eskiyi önce kenara al, indirme başarısızsa geri koy
        if (fs::exists(keep, ec)) fs::remove(keep, ec);
        fs::rename(old, keep, ec);
        if (ec) return err = "eski sürüm taşınamadı: " + ec.message(), false;
        if (!fetch_verified(net, userDir, f, nullptr, err)) {
            fs::rename(keep, old, ec);
            return false;
        }
        return true;
    }
    if (!fetch_verified(net, userDir, f, nullptr, err)) return false;
    if (fs::exists(keep, ec)) fs::remove(keep, ec);
    fs::rename(old, keep, ec);
    if (ec) return err = "yeni sürüm kuruldu ama eski jar taşınamadı: " + ec.message(), false;
    return true;
}

} // namespace hl

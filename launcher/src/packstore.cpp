// packstore.cpp — bkz. packstore.h
#include "packstore.h"

#include <algorithm>
#include <cctype>

#include "json.h"
#include "secure.h"
#include "sha256.h"
#include "sha512.h"

namespace hl {
namespace {

constexpr const char* kMr = "https://api.modrinth.com/v2/";
constexpr const char* kCf = "https://api.curseforge.com/v1/";

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool ends(const std::string& s, const char* e) {
    const std::size_t n = std::char_traits<char>::length(e);
    return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}
bool safe_file_name(const std::string& n) {
    if (n.empty() || n.size() > 200 || n == "." || n == ".." || n.find("..") != std::string::npos) return false;
    for (unsigned char c : n)
        if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
    return true;
}
bool ext_ok(PackKind k, const std::string& name) {
    const std::string l = lower(name);
    return k == PackKind::Mod ? ends(l, ".jar") : ends(l, ".zip");
}
bool hex_n(const std::string& s, std::size_t n) {
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
}

} // namespace

const char* pack_kind_modrinth(PackKind k) {
    switch (k) {
    case PackKind::ResourcePack: return "resourcepack";
    case PackKind::Shader: return "shader";
    case PackKind::DataPack: return "datapack";
    default: return "mod";
    }
}
int pack_kind_cf_class(PackKind k) {
    switch (k) {
    case PackKind::ResourcePack: return 12;
    case PackKind::Shader: return 6552;
    case PackKind::DataPack: return 6945;
    default: return 6;
    }
}
std::string pack_loaders_json(PackKind k, const std::string& modLoader) {
    switch (k) {
    case PackKind::ResourcePack: return "[\"minecraft\"]";
    case PackKind::Shader: return "[\"iris\",\"optifine\",\"canvas\",\"vanilla\"]";
    case PackKind::DataPack: return "[\"datapack\"]";
    default: return "[\"" + (modLoader.empty() ? std::string("fabric") : modLoader) + "\"]";
    }
}

std::string pack_search_url(PackKind k, const std::string& query, const std::string& mc, int offset) {
    const std::string facets = std::string("[[\"project_type:") + pack_kind_modrinth(k) + "\"],[\"versions:" + mc + "\"]]";
    return std::string(kMr) + "search?query=" + url_encode(query) + "&facets=" + url_encode(facets) + "&limit=20&offset=" +
           std::to_string(std::max(0, offset)) + (query.empty() ? "&index=downloads" : "");
}

std::string pack_versions_url(PackKind k, const std::string& project, const std::string& mc) {
    return std::string(kMr) + "project/" + url_encode(project) + "/version?loaders=" + url_encode(pack_loaders_json(k, "")) +
           "&game_versions=" + url_encode("[\"" + mc + "\"]");
}

bool pack_pick_version(PackKind k, const std::string& body, const std::string& mc, PackFileRef& out, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    bool found = false, release = false;
    for (const Json& v : j.a) {
        bool mcOk = false;
        for (const Json& g : v["game_versions"].a) mcOk |= g.str() == mc;
        if (!mcOk) continue;
        const Json* file = nullptr;
        for (const Json& f : v["files"].a)
            if (!file || (f["primary"].type == Json::Bool && f["primary"].b)) file = &f;
        if (!file) continue;
        const bool rel = v["version_type"].str() == "release";
        if (found && (release || !rel)) continue;
        out.url = (*file)["url"].str();
        out.name = (*file)["filename"].str();
        out.sha1 = lower((*file)["hashes"]["sha1"].str());
        out.sha512 = lower((*file)["hashes"]["sha512"].str());
        out.size = static_cast<long long>((*file)["size"].num());
        found = true, release = rel;
        if (release) break;
    }
    if (!found) err = std::string("Minecraft ") + mc + " için uyumlu " + pack_kind_modrinth(k) + " sürümü yok";
    return found;
}

bool pack_safe_modrinth(PackKind k, const PackFileRef& f, std::string& err) {
    if (!safe_file_name(f.name) || !ext_ok(k, f.name)) return err = "geçersiz dosya adı: " + f.name, false;
    if (f.url.rfind("https://cdn.modrinth.com/", 0) != 0) return err = "beklenmeyen indirme adresi: " + f.url, false;
    if (!hex_n(f.sha1, 40) || !hex_n(f.sha512, 128)) return err = "Modrinth dosya özeti eksik: " + f.name, false;
    return true;
}

int cf_loader_type(const std::string& l) {
    if (l == "forge") return 1;
    if (l == "fabric") return 4;
    if (l == "quilt") return 5;
    if (l == "neoforge") return 6;
    return 0;
}

std::string cf_search_url(PackKind k, const std::string& query, const std::string& mc, const std::string& loader, int offset) {
    std::string u = std::string(kCf) + "mods/search?gameId=432&classId=" + std::to_string(pack_kind_cf_class(k)) +
                    "&gameVersion=" + url_encode(mc) + "&pageSize=20&index=" + std::to_string(std::max(0, offset));
    if (!query.empty()) u += "&searchFilter=" + url_encode(query) + "&sortField=1";  // ilgi
    else u += "&sortField=6&sortOrder=desc";                                          // toplam indirme
    if (k == PackKind::Mod && cf_loader_type(loader) > 0) u += "&modLoaderType=" + std::to_string(cf_loader_type(loader));
    return u;
}

bool cf_parse_search(const std::string& body, const std::string& mc, std::vector<PackHit>& hits, int& total, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return err = "CurseForge yanıtı okunamadı: " + err, false;
    if (j["data"].type != Json::Arr) return err = "CurseForge yanıtında sonuç listesi yok", false;
    hits.clear();
    for (const Json& d : j["data"].a) {
        PackHit h;
        h.id = std::to_string(static_cast<long long>(d["id"].num()));
        h.title = d["name"].str();
        h.desc = d["summary"].str();
        h.downloads = static_cast<long long>(d["downloadCount"].num());
        if (!d["authors"].a.empty()) h.author = d["authors"][std::size_t{0}]["name"].str();
        h.url = d["links"]["websiteUrl"].str();
        int bestType = 99;
        for (const Json& f : d["latestFilesIndexes"].a) {
            if (f["gameVersion"].str() != mc) continue;
            const int t = static_cast<int>(f["releaseType"].num(3));  // 1 release, 2 beta, 3 alpha
            if (t < bestType) bestType = t, h.cfFileId = static_cast<long long>(f["fileId"].num());
        }
        if (h.id != "0" && !h.title.empty()) hits.push_back(std::move(h));
    }
    total = static_cast<int>(j["pagination"]["totalCount"].num(static_cast<double>(hits.size())));
    total = std::min(total, 10000);  // CF arama sayfalaması 10 000 ile sınırlı
    return true;
}

std::string cf_file_url(const std::string& modId, long long fileId) {
    return std::string(kCf) + "mods/" + url_encode(modId) + "/files/" + std::to_string(fileId);
}

bool cf_parse_file(const std::string& body, PackFileRef& out, std::string& err) {
    Json j;
    if (!json_parse(body, j, &err)) return err = "CurseForge yanıtı okunamadı: " + err, false;
    const Json& d = j["data"];
    out = PackFileRef{};
    out.name = d["fileName"].str();
    out.url = d["downloadUrl"].str();
    out.size = static_cast<long long>(d["fileLength"].num());
    for (const Json& h : d["hashes"].a)
        if (h["algo"].num() == 1) out.sha1 = lower(h["value"].str());
    if (out.url.empty()) return err = "manual", false;
    return true;
}

bool pack_safe_cf(PackKind k, const PackFileRef& f, std::string& err) {
    if (!safe_file_name(f.name) || !ext_ok(k, f.name)) return err = "geçersiz dosya adı: " + f.name, false;
    const std::string u = lower(f.url);
    if (u.rfind("https://edge.forgecdn.net/", 0) != 0 && u.rfind("https://mediafilez.forgecdn.net/", 0) != 0)
        return err = "beklenmeyen indirme adresi: " + f.url, false;
    if (!hex_n(f.sha1, 40)) return err = "CurseForge dosya özeti eksik: " + f.name, false;
    return true;
}

fs::path pack_dest_dir(PackKind k, const fs::path& gameDir, const fs::path& modsDir, const std::string& world) {
    switch (k) {
    case PackKind::ResourcePack: return gameDir / "resourcepacks";
    case PackKind::Shader: return gameDir / "shaderpacks";
    case PackKind::DataPack:
        if (world.empty() || !safe_file_name(world)) return {};
        return gameDir / "saves" / P(world) / "datapacks";
    default: return modsDir;
    }
}

std::vector<std::string> pack_worlds(const fs::path& gameDir) {
    std::vector<std::string> v;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(gameDir / "saves", ec))
        if (e.is_directory(ec) && fs::exists(e.path() / "level.dat", ec)) v.push_back(U(e.path().filename()));
    std::sort(v.begin(), v.end());
    return v;
}

bool pack_fetch(const PackNet& net, const PackFileRef& f, const fs::path& dir, const std::string& pinHost, Job* job, std::string& err) {
    std::error_code ec;
    if (dir.empty()) return err = "hedef klasör yok", false;
    fs::create_directories(dir / ".ppl_dl", ec);
    const fs::path dst = dir / P(f.name), tmp = dir / ".ppl_dl" / P(f.name);
    if (!path_within(dir, dst)) return err = "hedef klasörün dışında: " + f.name, false;
    std::string s256, s512;
    if (fs::is_regular_file(dst, ec) && hash_file_256_512(dst, s256, s512) && (f.sha512.empty() || s512 == f.sha512) &&
        sha1_file(dst) == f.sha1)
        return true;
    bool ok;
    if (net.download) ok = net.download(f.url, tmp, f.sha1, err);
    else {
        NetPolicy pol;
        pol.pinHost = pinHost;
        pol.maxBytes = 1024u << 20;
        ok = http_download(f.url, tmp, f.sha1, err, job ? &job->cancel : nullptr, &pol);
    }
    if (!ok) return fs::remove(tmp, ec), false;
    if (!f.sha512.empty() && (!hash_file_256_512(tmp, s256, s512) || s512 != f.sha512)) {
        fs::remove(tmp, ec);
        return err = "SHA-512 uyuşmuyor: " + f.name, false;
    }
    if (fs::exists(dst, ec)) fs::remove(dst, ec);
    fs::rename(tmp, dst, ec);
    fs::remove(dir / ".ppl_dl", ec);
    if (ec) return err = "taşınamadı: " + f.name, false;
    return true;
}

} // namespace hl

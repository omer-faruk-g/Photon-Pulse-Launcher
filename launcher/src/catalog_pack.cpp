// catalog_pack.cpp — v4.1 "Katalog için Paketle": tarama, Modrinth eşleştirme ve manifest (bkz. catalog_pack.h).
#include "catalog_pack.h"

#include "secure.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>

#include "json.h"
#include "sha512.h"

namespace hl {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool has(const Json& arr, const std::string& v) {
    for (const Json& x : arr.a)
        if (x.str() == v) return true;
    return false;
}

} // namespace

int PackScan::included() const {
    int n = 0;
    for (const auto& j : jars) n += j.known ? 1 : 0;
    return n;
}

bool catalog_parse_known(const std::string& resp, const std::string& sha512, const std::string& mc, const std::string& loader,
                         CatalogMod& out, std::string& reason) {
    Json j;
    if (!json_parse(resp, j) || j.type != Json::Obj) return reason = "Modrinth yanıtı okunamadı", false;
    const Json& v = j[sha512.c_str()];
    if (v.type != Json::Obj) return reason = "Modrinth'te bulunamadı (özel ya da değiştirilmiş jar)", false;
    for (const Json& f : v["files"].a) {
        if (lower(f["hashes"]["sha512"].str()) != sha512) continue;
        out = {};
        out.project = v["project_id"].str(), out.version = v["id"].str();
        out.file = f["filename"].str(), out.url = f["url"].str();
        out.size = static_cast<long long>(f["size"].num(0));
        out.sha1 = lower(f["hashes"]["sha1"].str()), out.sha512 = sha512;
        out.name = v["name"].str(out.file);
        if (out.name.size() > 64) out.name.resize(64);
        std::string e;
        if (!catalog_safe_url(out, e)) return reason = "Modrinth dışı ya da geçersiz adres", false;
        if (!catalog_valid_hex(out.sha1, 40) || out.size <= 0) return reason = "Modrinth kaydı eksik", false;
        if (!has(v["game_versions"], mc)) return reason = "Minecraft " + mc + " ile uyumlu değil", false;
        if (!has(v["loaders"], loader) && !(loader == "quilt" && has(v["loaders"], "fabric")))
            return reason = loader + " yükleyicisiyle uyumlu değil", false;
        return true;
    }
    return reason = "Modrinth'te bulunamadı (özel ya da değiştirilmiş jar)", false;
}

bool catalog_pack_scan(const std::vector<fs::path>& dirs, const std::string& mc, const std::string& loader,
                       const CatalogPost& post, Job* job, PackScan& out, std::string& err) {
    out = {};
    std::set<std::string> seen;
    std::error_code ec;
    if (job) job->stage("Jar özetleri hesaplanıyor");
    for (const fs::path& dir : dirs)
        for (fs::directory_iterator it(dir, ec), e; !ec && it != e; it.increment(ec)) {
            const fs::path p = it->path();
            if (!it->is_regular_file(ec) || lower(U(p.extension())) != ".jar") continue;
            PackJar jar;
            jar.path = p, jar.file = U(p.filename());
            if (!hash_file_256_512(p, jar.sha256, jar.sha512) || !seen.insert(jar.sha512).second) continue;
            if (lower(jar.file).rfind("hybridengine", 0) == 0) jar.reason = "HybridEngine: launcher kendisi ekler";
            out.jars.push_back(std::move(jar));
            if (job && job->cancel) return err = "iptal edildi", false;
        }
    std::sort(out.jars.begin(), out.jars.end(), [](const PackJar& a, const PackJar& b) { return lower(a.file) < lower(b.file); });
    std::string body = "{\"hashes\":[";
    int n = 0;
    for (const auto& j : out.jars)
        if (j.reason.empty()) body += (n++ ? ",\"" : "\"") + j.sha512 + "\"";
    body += "],\"algorithm\":\"sha512\"}";
    if (n == 0) return true;
    if (job) job->stage("Modrinth'te aranıyor");
    std::string resp;
    if (!post || !post("https://api.modrinth.com/v2/version_files", body, resp))
        return err = "Modrinth'e ulaşılamadı, paket doğrulanamadı", false;
    std::set<std::string> files;
    for (auto& j : out.jars) {
        if (!j.reason.empty()) continue;
        j.known = catalog_parse_known(resp, j.sha512, mc, loader, j.mod, j.reason);
        if (!j.known) continue;
        j.mod.sha256 = j.sha256;
        if (!files.insert(lower(j.mod.file)).second) j.known = false, j.reason = "aynı dosya adı iki kez";
    }
    std::size_t cut = 0;
    for (auto& j : out.jars)
        if (j.known && ++cut > static_cast<std::size_t>(kCatMaxMods)) j.known = false, j.reason = "150 mod sınırı aşıldı";
    return true;
}

std::string catalog_pack_id(const std::string& name) {
    // Türkçe harfler ASCII karşılığına (ç->c, ğ->g, ı/İ->i, ö->o, ş->s, ü->u), diğer her şey '-'.
    static const std::pair<const char*, char> kTr[] = {{"ç", 'c'}, {"Ç", 'c'}, {"ğ", 'g'}, {"Ğ", 'g'}, {"ı", 'i'}, {"İ", 'i'},
                                                       {"ö", 'o'}, {"Ö", 'o'}, {"ş", 's'}, {"Ş", 's'}, {"ü", 'u'}, {"Ü", 'u'}};
    std::string ascii;
    for (std::size_t i = 0; i < name.size();) {
        bool hit = false;
        for (const auto& [from, to] : kTr)
            if (name.compare(i, std::strlen(from), from) == 0) {
                ascii.push_back(to), i += std::strlen(from), hit = true;
                break;
            }
        if (!hit) ascii.push_back(name[i++]);
    }
    std::string s;
    for (unsigned char ch : lower(ascii)) {
        if (std::isalnum(ch)) s.push_back(static_cast<char>(ch));
        else if (!s.empty() && s.back() != '-') s.push_back('-');
    }
    while (!s.empty() && s.back() == '-') s.pop_back();
    if (s.size() > 40) s.resize(40);
    while (!s.empty() && s.back() == '-') s.pop_back();
    return s.size() >= 3 ? s : "paket" + (s.empty() ? "" : "-" + s);
}

CatalogPack catalog_pack_build(const PackScan& s, const Category& k, const std::string& mc, const std::string& name,
                               const std::string& tag, const std::string& desc, const CatalogBench& bench) {
    CatalogPack p;
    p.id = catalog_pack_id(name), p.name = name, p.description = desc, p.tag = tag;
    p.mc = mc, p.loader = k.selLoader == "quilt" ? "quilt" : "fabric";
    p.xmxMb = std::clamp(k.xmxMb, 1024, 16384);
    p.hudFps = k.hudFps, p.hudCps = k.hudCps, p.hudPing = k.hudPing, p.hudZoom = k.hudZoom;
    p.zoomKey = k.zoomKey, p.zoomFactor = k.zoomFactor;
    for (const auto& q : k.quick)  // v6.2: katalogun kabul etmeyeceği (yönetici/ekonomi) komutlar pakete girmez
        if (pack_quick_cmd_safe(q.cmd)) p.quick.push_back(q);
    p.bench = bench;
    for (const auto& j : s.jars)
        if (j.known) p.mods.push_back(j.mod);
    return p;
}

bool catalog_pack_write(const fs::path& mcDir, const CatalogPack& p, fs::path& out, std::string& err) {
    const fs::path dir = mcDir / "photonpulse" / "exports";
    std::error_code ec;
    fs::create_directories(dir, ec);
    out = dir / P(p.id + ".pplpack.json");
    if (!write_text(out, catalog_pack_json(p))) return err = "yazılamadı: " + U(out), false;
    return true;
}

} // namespace hl

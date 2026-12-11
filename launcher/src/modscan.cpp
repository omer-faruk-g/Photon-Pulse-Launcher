// modscan.cpp — bkz. modscan.h
#include "modscan.h"

#include <algorithm>
#include <cctype>

#include "json.h"
#include "modpack.h"
#include "net.h"
#include "sha512.h"

namespace hl {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_hex(const std::string& s, std::size_t n) {
    if (s.size() != n) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

std::string cache_key(const fs::path& p) {
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    const auto t = fs::last_write_time(p, ec).time_since_epoch().count();
    return U(p) + "|" + std::to_string(size) + "|" + std::to_string(static_cast<long long>(t));
}

bool move_to(const fs::path& from, const fs::path& dir, bool mayReplace, fs::path& out, std::string& err) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path to = dir / from.filename();
    if (!mayReplace && fs::exists(to, ec)) {
        err = "ayni adli dosya zaten var: " + U(to);
        return false;
    }
    fs::rename(from, to, ec);
    if (ec) {
        err = "tasinamadi (oyun acik mi?): " + U(from.filename()) + " — " + ec.message();
        return false;
    }
    out = to;
    return true;
}

} // namespace

bool is_sha256_hex(const std::string& s) { return is_hex(s, 64); }

std::string virustotal_url(const std::string& sha256) {
    return is_sha256_hex(sha256) ? "https://www.virustotal.com/gui/file/" + sha256 : std::string();
}

std::string modrinth_request_body(const std::vector<std::string>& sha512) {
    std::string b = "{\"hashes\":[";
    for (std::size_t i = 0; i < sha512.size(); ++i) b += (i ? ",\"" : "\"") + sha512[i] + "\"";
    return b + "],\"algorithm\":\"sha512\"}";
}

// Yanıt: { "<sha512>": { version nesnesi }, ... } — yalnızca Modrinth'te kayıtlı dosyalar anahtar olur.
bool modrinth_parse_known(const std::string& resp, const std::vector<std::string>& asked, std::set<std::string>& known,
                          std::string& err) {
    Json j;
    if (!json_parse(resp, j, &err)) {
        err = "Modrinth yaniti okunamadi: " + err;
        return false;
    }
    if (j.type != Json::Obj) {
        err = "Modrinth yaniti beklenmedik bicimde";
        return false;
    }
    const std::set<std::string> want(asked.begin(), asked.end());
    for (const auto& kv : j.o) {
        const std::string h = lower(kv.first);
        if (want.count(h) && kv.second.type == Json::Obj) known.insert(h);
    }
    return true;
}

bool modrinth_lookup(const std::vector<std::string>& sha512, std::set<std::string>& known, std::string& err) {
    for (std::size_t i = 0; i < sha512.size(); i += 100) {  // istek başına en çok 100 özet
        const std::vector<std::string> part(sha512.begin() + i, sha512.begin() + std::min(sha512.size(), i + 100));
        std::string resp;
        if (!https_post_json("api.modrinth.com", "/v2/version_files", modrinth_request_body(part), resp, err)) return false;
        if (!modrinth_parse_known(resp, part, known, err)) return false;
    }
    return true;
}

ModScanResult mod_scan(const ModScanJob& job, const ModLookup& lookup) {
    ModScanResult r;
    r.knownSha512 = job.knownSha512;
    std::vector<ModJar> jars;
    for (const auto& p : modpack_unlisted_jars(job.game)) {
        ModJar m{p, U(p.filename()), {}, {}};
        const std::string key = cache_key(p);
        if (auto it = job.hashCache.find(key); it != job.hashCache.end()) {
            m.sha256 = it->second.first, m.sha512 = it->second.second;
        } else if (!hash_file_256_512(p, m.sha256, m.sha512)) {
            continue;  // okunamayan dosya (silinmiş/kilitli): bir sonraki taramada yeniden denenir
        }
        r.hashCache[key] = {m.sha256, m.sha512};
        if (job.approved.count(m.sha256)) continue;
        jars.push_back(std::move(m));
    }
    r.checked = static_cast<int>(jars.size());
    std::vector<std::string> ask;
    for (const auto& m : jars)
        if (!r.knownSha512.count(m.sha512)) ask.push_back(m.sha512);
    if (!ask.empty()) {
        std::string err;
        const bool ok = lookup ? lookup(ask, r.knownSha512, err) : modrinth_lookup(ask, r.knownSha512, err);
        if (!ok) {
            r.lookupFailed = true;
            r.err = err;
            return r;  // doğrulanamadı: "doğrulanmamış" diye işaretlenmez (çevrimdışı oyun engellenmez)
        }
    }
    for (auto& m : jars)
        if (!r.knownSha512.count(m.sha512)) r.unverified.push_back(std::move(m));
    return r;
}

fs::path mod_hold_dir(const fs::path& game) { return game / "mods" / ".hybrid_hold"; }

std::vector<ModJar> mod_list_held(const fs::path& game) {
    std::vector<ModJar> out;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(mod_hold_dir(game), ec)) {
        const fs::path& p = d.path();
        if (!d.is_regular_file(ec) || lower(U(p.extension())) != ".jar") continue;
        ModJar m{p, U(p.filename()), {}, {}};
        if (hash_file_256_512(p, m.sha256, m.sha512)) out.push_back(std::move(m));
    }
    return out;
}

bool mod_hold(const fs::path& game, ModJar& jar, std::string& err) {
    return move_to(jar.path, mod_hold_dir(game), true, jar.path, err);
}

bool mod_release(const fs::path& game, ModJar& jar, std::string& err) {
    return move_to(jar.path, game / "mods", false, jar.path, err);
}

bool mod_disable(const fs::path& game, ModJar& jar, std::string& err) {
    return move_to(jar.path, game / "mods" / ".hybrid_disabled", true, jar.path, err);
}

} // namespace hl

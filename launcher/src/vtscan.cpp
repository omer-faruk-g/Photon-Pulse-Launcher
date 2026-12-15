// vtscan.cpp — bkz. vtscan.h
#include "vtscan.h"

#include <algorithm>
#include <cctype>

#include "json.h"
#include "net.h"
#include "sha512.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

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

std::vector<fs::path> jars_in(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(dir, ec))
        if (d.is_regular_file(ec) && lower(U(d.path().extension())) == ".jar") out.push_back(d.path());
    std::sort(out.begin(), out.end());
    return out;
}

bool move_to(const fs::path& from, const fs::path& dir, bool mayReplace, fs::path& out, std::string& err) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path to = dir / from.filename();
    if (!mayReplace && fs::exists(to, ec)) return err = "aynı adlı dosya zaten var: " + U(to), false;
    fs::rename(from, to, ec);
    if (ec) return err = "taşınamadı (oyun açık mı?): " + U(from.filename()) + " — " + ec.message(), false;
    out = to;
    return true;
}

} // namespace

bool is_sha256_hex(const std::string& s) { return is_hex(s, 64); }

std::string virustotal_url(const std::string& sha256) {
    return is_sha256_hex(sha256) ? "https://www.virustotal.com/gui/file/" + sha256 : std::string();
}

bool open_in_browser(const std::string& url, std::string& err) {
    if (url.rfind("https://", 0) != 0) return err = "yalnızca https adresi açılır", false;
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, url.data(), static_cast<int>(url.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, url.data(), static_cast<int>(url.size()), w.data(), n);
    const auto rc = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (rc <= 32) return err = "tarayıcı açılamadı (ShellExecute " + std::to_string(rc) + ")", false;
    return true;
#else
    const std::string x = opener_command();  // v7.0: macOS /usr/bin/open
    if (x.empty()) return err = "xdg-open / open bulunamadı", false;
    return spawn_detached({x, url}, exe_dir(), data_file("xdg-open.log"), err) > 0;
#endif
}

std::string modrinth_hashes_body(const std::vector<std::string>& sha512) {
    std::string b = "{\"hashes\":[";
    for (std::size_t i = 0; i < sha512.size(); ++i) b += (i ? ",\"" : "\"") + sha512[i] + "\"";
    return b + "],\"algorithm\":\"sha512\"}";
}

// Yanıt: { "<sha512>": { version nesnesi }, ... } — yalnızca Modrinth'te kayıtlı dosyalar anahtar olur.
bool modrinth_parse_known(const std::string& resp, const std::vector<std::string>& asked, std::set<std::string>& known,
                          std::string& err) {
    Json j;
    if (!json_parse(resp, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    if (j.type != Json::Obj) return err = "Modrinth yanıtı beklenmedik biçimde", false;
    const std::set<std::string> want(asked.begin(), asked.end());
    for (const auto& kv : j.o) {
        const std::string h = lower(kv.first);
        if (want.count(h) && kv.second.type == Json::Obj) known.insert(h);
    }
    return true;
}

bool modrinth_known(const std::vector<std::string>& sha512, std::set<std::string>& known, std::string& err) {
    for (std::size_t i = 0; i < sha512.size(); i += 100) {  // istek başına en çok 100 özet
        const std::vector<std::string> part(sha512.begin() + i, sha512.begin() + std::min(sha512.size(), i + 100));
        const HttpResult r = http_post("https://api.modrinth.com/v2/version_files", modrinth_hashes_body(part),
                                       "application/json");
        if (!r.ok()) return err = r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err, false;
        if (!modrinth_parse_known(r.body, part, known, err)) return false;
    }
    return true;
}

VtScanResult vt_scan(const VtScanJob& job, const VtLookup& lookup) {
    VtScanResult r;
    r.knownSha512 = job.knownSha512;
    std::vector<VtJar> jars;
    for (const auto& p : jars_in(job.dir)) {
        VtJar m{p, U(p.filename()), {}, {}};
        const std::string key = cache_key(p);
        if (auto it = job.hashCache.find(key); it != job.hashCache.end()) {
            m.sha256 = it->second.first, m.sha512 = it->second.second;
        } else if (!hash_file_256_512(p, m.sha256, m.sha512)) {
            continue;  // okunamayan dosya: bir sonraki taramada yeniden denenir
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
        const bool ok = lookup ? lookup(ask, r.knownSha512, err) : modrinth_known(ask, r.knownSha512, err);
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

fs::path vt_hold_dir(const fs::path& dir) { return dir / ".hold"; }

std::vector<VtJar> vt_list_held(const fs::path& dir) {
    std::vector<VtJar> out;
    for (const auto& p : jars_in(vt_hold_dir(dir))) {
        VtJar m{p, U(p.filename()), {}, {}};
        if (hash_file_256_512(p, m.sha256, m.sha512)) out.push_back(std::move(m));
    }
    return out;
}

bool vt_hold(const fs::path& dir, VtJar& jar, std::string& err) { return move_to(jar.path, vt_hold_dir(dir), true, jar.path, err); }
bool vt_release(const fs::path& dir, VtJar& jar, std::string& err) { return move_to(jar.path, dir, false, jar.path, err); }
bool vt_disable(const fs::path& dir, VtJar& jar, std::string& err) {
    return move_to(jar.path, dir / ".disabled", true, jar.path, err);
}

} // namespace hl

// updater.cpp — bkz. updater.h
#include "updater.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "json.h"
#include "launch.h"
#include "engine_inst.h"
#include "sha256.h"
#include "stb_image.h"  // yalnızca zlib çözücü (uygulama skin.cpp'de)

namespace hl {
namespace {

constexpr const char* kWorkflow = ".github/workflows/on-demand-build.yml";
constexpr std::uintmax_t kMaxZip = 768ull << 20;
constexpr std::uint64_t kMaxEntry = 512ull << 20;

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool is_hex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c)) || std::isupper(static_cast<unsigned char>(c))) return false;
    return true;
}
long long now_s() {
    return static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::system_clock::now().time_since_epoch()).count());
}
// Zip adı güvenli mi: yalnızca kök düzeyde düz dosya adı (klasör, "..", sürücü harfi yok).
bool safe_name(const std::string& n) {
    if (n.empty() || n.size() > 128 || n[0] == '.') return false;
    for (char c : n)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' || c == '+')) return false;
    return true;
}

// ---- zip ----
std::uint64_t rd(const std::string& d, std::size_t o, int n) {
    std::uint64_t v = 0;
    for (int i = n - 1; i >= 0; --i) v = v << 8 | static_cast<unsigned char>(d[o + static_cast<std::size_t>(i)]);
    return v;
}
struct ZEnt {
    std::uint32_t method = 0;
    std::uint64_t csize = 0, usize = 0, off = 0;
};
bool zip_index(const std::string& d, std::map<std::string, ZEnt>& out, std::string& err) {
    if (d.size() < 22) return err = "zip çok kısa", false;
    const std::size_t lo = d.size() > 65557 ? d.size() - 65557 : 0;
    std::size_t eocd = std::string::npos;
    for (std::size_t i = d.size() - 22 + 1; i-- > lo;)
        if (rd(d, i, 4) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return err = "zip dizini yok", false;
    std::uint64_t count = rd(d, eocd + 10, 2), cdOff = rd(d, eocd + 16, 4);
    if ((count == 0xFFFF || cdOff == 0xFFFFFFFFu) && eocd >= 20 && rd(d, eocd - 20, 4) == 0x07064b50) {  // Zip64
        const std::uint64_t z = rd(d, eocd - 20 + 8, 8);
        if (z + 56 > d.size() || rd(d, static_cast<std::size_t>(z), 4) != 0x06064b50) return err = "zip64 dizini bozuk", false;
        count = rd(d, static_cast<std::size_t>(z) + 32, 8);
        cdOff = rd(d, static_cast<std::size_t>(z) + 48, 8);
    }
    if (count > 4096) return err = "zip: çok fazla dosya", false;
    std::size_t o = static_cast<std::size_t>(cdOff);
    for (std::uint64_t k = 0; k < count; ++k) {
        if (o + 46 > d.size() || rd(d, o, 4) != 0x02014b50) return err = "zip dizini bozuk", false;
        const std::size_t n = rd(d, o + 28, 2), e = rd(d, o + 30, 2), c = rd(d, o + 32, 2);
        if (o + 46 + n + e > d.size()) return err = "zip dizini bozuk", false;
        ZEnt z;
        z.method = static_cast<std::uint32_t>(rd(d, o + 10, 2));
        z.csize = rd(d, o + 20, 4), z.usize = rd(d, o + 24, 4), z.off = rd(d, o + 42, 4);
        // Zip64 ek alanı: yalnızca 0xFFFFFFFF olan değerler sırayla bulunur (usize, csize, off).
        for (std::size_t x = o + 46 + n; x + 4 <= o + 46 + n + e;) {
            const std::size_t id = rd(d, x, 2), len = rd(d, x + 2, 2);
            if (x + 4 + len > o + 46 + n + e) break;
            if (id == 1) {
                std::size_t p = x + 4;
                auto take = [&](std::uint64_t& v) {
                    if (v == 0xFFFFFFFFu && p + 8 <= x + 4 + len) v = rd(d, p, 8), p += 8;
                };
                take(z.usize), take(z.csize), take(z.off);
            }
            x += 4 + len;
        }
        out[d.substr(o + 46, n)] = z;
        o += 46 + n + e + c;
    }
    return true;
}
bool zip_read(const std::string& d, const ZEnt& z, std::string& out, std::string& err) {
    if (z.off + 30 > d.size() || rd(d, static_cast<std::size_t>(z.off), 4) != 0x04034b50) return err = "zip girdisi bozuk", false;
    const std::size_t start = static_cast<std::size_t>(z.off) + 30 + rd(d, static_cast<std::size_t>(z.off) + 26, 2) +
                              rd(d, static_cast<std::size_t>(z.off) + 28, 2);
    if (start + z.csize > d.size() || z.usize > kMaxEntry) return err = "zip girdisi bozuk ya da çok büyük", false;
    if (z.method == 0) {
        if (z.csize != z.usize) return err = "zip girdisi bozuk", false;
        out = d.substr(start, static_cast<std::size_t>(z.csize));
        return true;
    }
    if (z.method != 8 || z.csize > 0x7fffffffu || z.usize > 0x7fffffffu) return err = "zip: desteklenmeyen sıkıştırma", false;
    out.assign(static_cast<std::size_t>(z.usize), '\0');  // zip bombası: çıktı dizindeki boyutla sınırlı
    const int len = stbi_zlib_decode_noheader_buffer(out.empty() ? nullptr : &out[0], static_cast<int>(z.usize),
                                                     d.data() + start, static_cast<int>(z.csize));
    if (len < 0 || static_cast<std::uint64_t>(len) != z.usize) return out.clear(), err = "zip açılamadı", false;
    return true;
}

bool read_file(const fs::path& p, std::string& out, std::uintmax_t limit) {
    std::error_code ec;
    const auto sz = fs::file_size(p, ec);
    if (ec || sz > limit) return false;
#ifdef _WIN32
    FILE* f = _wfopen(p.wstring().c_str(), L"rb");
#else
    FILE* f = std::fopen(p.c_str(), "rb");
#endif
    if (!f) return false;
    out.resize(static_cast<std::size_t>(sz));
    const std::size_t n = out.empty() ? 0 : std::fread(&out[0], 1, out.size(), f);
    std::fclose(f);
    return n == out.size();
}
bool write_file(const fs::path& p, const std::string& data) {
#ifdef _WIN32
    FILE* f = _wfopen(p.wstring().c_str(), L"wb");
#else
    FILE* f = std::fopen(p.c_str(), "wb");
#endif
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}
std::string sha256_str(const std::string& s) {
    Sha256 h;
    h.update(s.data(), s.size());
    return h.hex();
}

std::string launcher_file(const std::string& platform) { return platform == "windows" ? "HybridLauncher.exe" : "HybridLauncher"; }
std::string pplg_file(const std::string& platform) { return platform == "windows" ? "pplg.exe" : "pplg"; }
bool is_engine_jar(const std::string& n) {
    return n.size() > 17 && n.rfind("hybridengine-", 0) == 0 && n.compare(n.size() - 4, 4, ".jar") == 0;
}

void log_line(const std::string& s) {
    std::string prev;
    read_text(data_file("update.log"), prev);
    if (prev.size() > 64 * 1024) prev = prev.substr(prev.size() - 32 * 1024);
    char ts[32];
    const std::time_t t = std::time(nullptr);
    std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    write_text(data_file("update.log"), prev + ts + "  " + s + "\n");
}

} // namespace

// ---------------------------------------------------------------- saf yardımcılar

int upd_compare(const std::string& a, const std::string& b) {
    auto parts = [](const std::string& s) {
        std::vector<long> v;
        std::size_t i = (!s.empty() && (s[0] == 'v' || s[0] == 'V')) ? 1 : 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
            long n = 0;
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) && n < 100000000) n = n * 10 + (s[i++] - '0');
            v.push_back(n);
            if (i < s.size() && s[i] == '.') ++i;
            else break;
        }
        while (!v.empty() && v.back() == 0) v.pop_back();
        return v;
    };
    const auto x = parts(a), y = parts(b);
    for (std::size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
        const long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

std::string upd_parse_version(const std::string& h) {
    const std::size_t k = h.find("kLauncherVersion");
    if (k == std::string::npos) return "";
    const std::size_t q1 = h.find('"', k);
    const std::size_t nl = h.find('\n', k);
    if (q1 == std::string::npos || (nl != std::string::npos && q1 > nl)) return "";
    const std::size_t q2 = h.find('"', q1 + 1);
    if (q2 == std::string::npos || q2 - q1 > 24) return "";
    std::string v = h.substr(q1 + 1, q2 - q1 - 1);
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
    if (v.empty() || !std::isdigit(static_cast<unsigned char>(v[0]))) return "";
    for (char c : v)
        if (!std::isdigit(static_cast<unsigned char>(c)) && c != '.') return "";
    return v;
}

std::string upd_platform() {
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    return "windows";
#elif defined(__linux__) && defined(__x86_64__)
    return "linux";
#elif defined(__APPLE__)
    return "macos";
#else
    return "";  // derlenen ikililer yalnızca x86_64
#endif
}

bool upd_notify_only(const std::string& platform) { return platform == "macos"; }

bool upd_check_run(const Json& run, const std::string& repo, const std::string& platform, std::string& err) {
    const std::string path = run["path"].str();
    if (path != kWorkflow && path.rfind(std::string(kWorkflow) + "@", 0) != 0) return err = "derleme iş akışı değil", false;
    if (lower(run["repository"]["full_name"].str()) != lower(repo)) return err = "başka depo", false;
    if (run["head_branch"].str() != "main") return err = "main dalı değil", false;
    if (run["event"].str() != "workflow_dispatch") return err = "beklenmeyen tetikleyici", false;
    if (run["status"].str() != "completed" || run["conclusion"].str() != "success") return err = "derleme başarılı değil", false;
    if (run["display_title"].str() != "PPL " + platform + " build") return err = "başka platformun derlemesi", false;
    const std::string sha = run["head_sha"].str();
    if (sha.size() != 40) return err = "commit yok", false;
    for (char c : sha)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return err = "commit geçersiz", false;
    return true;
}

std::map<std::string, std::string> upd_parse_sums(const std::string& text) {
    std::map<std::string, std::string> out;
    Json j;
    if (!json_parse(text, j) || j.type != Json::Arr) return out;
    for (const Json& a : j.a) {
        if (a["title"].str() != "SHA256") continue;
        const std::string m = a["message"].str();
        const std::size_t sp = m.find_first_of(" \t");
        if (sp == std::string::npos) continue;
        std::string file = m.substr(0, sp), sha = m.substr(m.find_first_not_of(" \t", sp));
        while (!sha.empty() && std::isspace(static_cast<unsigned char>(sha.back()))) sha.pop_back();
        if (safe_name(file) && is_hex64(sha)) out[file] = sha;
    }
    return out;
}

bool upd_required_files(const std::string& platform, const std::map<std::string, std::string>& sums,
                        std::vector<std::string>& names, std::string& err) {
    names.clear();
    for (const std::string& n : {launcher_file(platform), pplg_file(platform)}) {
        if (!sums.count(n)) return err = "parmak izi eksik: " + n, false;
        names.push_back(n);
    }
    std::string jar;
    for (const auto& [n, s] : sums)
        if (is_engine_jar(n)) {
            if (!jar.empty()) return err = "birden çok HybridEngine jar'ı", false;
            jar = n;
        }
    if (jar.empty()) return err = "parmak izi eksik: hybridengine jar", false;
    names.push_back(jar);
    return true;
}

bool upd_zip_extract(const fs::path& zipPath, const std::map<std::string, std::string>& want, const fs::path& outDir,
                     std::string& err) {
    std::string d;
    if (!read_file(zipPath, d, kMaxZip)) return err = "zip okunamadı: " + U(zipPath), false;
    std::map<std::string, ZEnt> ents;
    if (!zip_index(d, ents, err)) return false;
    std::error_code ec;
    fs::create_directories(outDir, ec);
    for (const auto& [name, sha] : want) {
        if (!safe_name(name)) return err = "geçersiz dosya adı: " + name, false;
        const auto it = ents.find(name);
        if (it == ents.end()) return err = "zip içinde yok: " + name, false;
        std::string data;
        if (!zip_read(d, it->second, data, err)) return err += " (" + name + ")", false;
        const std::string got = sha256_str(data);
        if (got != sha) return err = "SHA-256 uyuşmuyor: " + name + " (" + got.substr(0, 12) + "... != " + sha.substr(0, 12) + "...)", false;
        if (!write_file(outDir / P(name), data)) return err = "yazılamadı: " + U(outDir / P(name)), false;
    }
    return true;
}

// ---------------------------------------------------------------- hazırlanan güncelleme

fs::path update_root() { return data_dir() / "update"; }

bool upd_write_stage(const fs::path& dir, const StagedUpdate& s, std::string& err) {
    std::string j = "{\n  \"version\": \"" + json_escape(s.version) + "\",\n  \"platform\": \"" + json_escape(s.platform) +
                    "\",\n  \"run\": \"" + json_escape(s.runId) + "\",\n  \"files\": {";
    bool first = true;
    for (const auto& [n, h] : s.files) {
        j += std::string(first ? "\n" : ",\n") + "    \"" + json_escape(n) + "\": \"" + h + "\"";
        first = false;
    }
    j += "\n  }\n}\n";
    if (!write_text(dir / "staged.json", j)) return err = "yazılamadı: " + U(dir / "staged.json"), false;
    return true;
}

bool upd_read_stage(const fs::path& dir, StagedUpdate& s, std::string& err) {
    std::string text;
    if (!read_text(dir / "staged.json", text)) return err = "hazır güncelleme yok", false;
    Json j;
    if (!json_parse(text, j, &err)) return false;
    s = {};
    s.dir = dir;
    s.version = j["version"].str();
    s.platform = j["platform"].str();
    s.runId = j["run"].str();
    for (const auto& [n, h] : j["files"].o) s.files[n] = h.str();
    if (upd_parse_version("kLauncherVersion = \"" + s.version + "\"").empty()) return err = "sürüm geçersiz", false;
    if (s.platform != upd_platform()) return err = "başka platform", false;
    std::vector<std::string> names;
    if (!upd_required_files(s.platform, s.files, names, err)) return false;
    for (const auto& [n, h] : s.files) {
        if (!safe_name(n)) return err = "geçersiz dosya adı", false;
        if (sha256_file(dir / P(n)) != h) return err = "hazır dosya bozuk: " + n, false;
    }
    return true;
}

bool upd_apply(const StagedUpdate& s, const fs::path& exeDir, const std::string& launcherName, const fs::path& engineDir,
               std::string& log, std::string& err) {
    struct Done {
        fs::path target, backup;  // backup boşsa dosya yeni oluşturuldu
    };
    std::vector<Done> done;
    std::error_code ec;
    auto rollback = [&] {
        for (auto it = done.rbegin(); it != done.rend(); ++it) {
            std::error_code e;
            if (it->backup.empty()) fs::remove(it->target, e);
            else fs::remove(it->target, e), fs::rename(it->backup, it->target, e);
        }
    };
    auto put = [&](const std::string& name, const fs::path& target, bool exec) -> bool {
        const fs::path src = s.dir / P(name);
        const bool existed = fs::exists(target, ec);
#ifdef _WIN32
        (void)exec;  // Windows'ta çalıştırma izni yok
        // Çalışan exe silinemez ama yeniden adlandırılabilir: .old sonraki açılışta silinir.
        fs::path backup;
        if (existed) {
            backup = target;
            backup += ".old";
            for (int i = 1; fs::exists(backup, ec) && (fs::remove(backup, ec), fs::exists(backup, ec)) && i < 9; ++i)
                backup = target, backup += ".old" + std::to_string(i);
            fs::rename(target, backup, ec);
            if (ec) return err = "yeniden adlandırılamadı: " + U(target) + " (" + ec.message() + ")", false;
        }
        fs::copy_file(src, target, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            std::error_code e;
            if (existed) fs::rename(backup, target, e);
            return err = "yazılamadı: " + U(target) + " (" + ec.message() + ")", false;
        }
        done.push_back({target, backup});
#else
        // Linux: önce .new yazılır, sonra atomik rename (çalışan süreç eski inode'u kullanmaya devam eder).
        fs::path tmp = target;
        tmp += ".new";
        fs::copy_file(src, tmp, fs::copy_options::overwrite_existing, ec);
        if (ec) return err = "yazılamadı: " + U(tmp) + " (" + ec.message() + ")", false;
        if (exec)
            fs::permissions(tmp, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                     fs::perms::others_read | fs::perms::others_exec, ec);
        fs::path backup;
        if (existed) {
            backup = target;
            backup += ".old";
            fs::remove(backup, ec);
            fs::create_hard_link(target, backup, ec);  // geri alma için (aynı dosya sistemi)
            if (ec) fs::copy_file(target, backup, fs::copy_options::overwrite_existing, ec);
            if (ec) backup.clear();
        }
        fs::rename(tmp, target, ec);
        if (ec) {
            std::error_code e;
            fs::remove(tmp, e);
            return err = "değiştirilemedi: " + U(target) + " (" + ec.message() + ")", false;
        }
        if (existed && backup.empty()) backup = fs::path();  // geri alınamaz ama yeni dosya zaten doğrulandı
        done.push_back({target, existed ? backup : fs::path()});
#endif
        log += "  " + U(target) + "\n";
        return true;
    };
    (void)ec;
    for (const auto& [name, sha] : s.files) {
        if (name == launcher_file(s.platform)) {
            if (!put(name, exeDir / P(launcherName), true)) return rollback(), false;
        } else if (name == pplg_file(s.platform)) {
            if (!put(name, exeDir / P(name), true)) return rollback(), false;
        }
    }
    for (const auto& [name, sha] : s.files) {
        if (!is_engine_jar(name) || engineDir.empty()) continue;
        const fs::path t = engineDir / P(name);
        if (sha256_file(t) == sha) continue;  // zaten var
        fs::create_directories(engineDir, ec);
        if (!put(name, t, false)) return rollback(), false;
    }
    return true;
}

void upd_cleanup_old(const fs::path& exeDir) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(exeDir, ec)) {
        const std::string n = U(e.path().filename());
        const std::size_t k = n.rfind(".old");
        if (k == std::string::npos || (n.rfind("HybridLauncher", 0) != 0 && n.rfind("pplg", 0) != 0)) continue;
        const std::string tail = n.substr(k + 4);
        if (tail.empty() || (tail.size() == 1 && std::isdigit(static_cast<unsigned char>(tail[0])))) {
            std::error_code e2;
            fs::remove(e.path(), e2);
        }
    }
}

bool upd_apply_at_start(int argc, char** argv, bool relaunch) {
    // Yol dosyalar değişmeden alınır: Linux'ta /proc/self/exe değiştirilen dosya için "... (deleted)" gösterir.
    const fs::path self = exe_path(), selfDir = exe_dir();
    upd_cleanup_old(selfDir);
    if (std::getenv("PPL_NO_UPDATE")) return false;
    const fs::path dir = update_root() / "staged";
    std::error_code ec;
    if (!fs::exists(dir / "staged.json", ec)) return false;
    StagedUpdate s;
    std::string err;
    if (!upd_read_stage(dir, s, err) || upd_compare(s.version, kLauncherVersion) <= 0) {
        log_line("hazır güncelleme atıldı: " + (err.empty() ? "sürüm yeni değil (" + s.version + ")" : err));
        fs::remove_all(dir, ec);
        return false;
    }
    Config c;
    std::string cerr;
    config_load(c, cerr);
    fs::path engine;
    if (!c.mcDir.empty() && fs::is_directory(P(c.mcDir), ec)) engine = engine_dir(c);
    std::string log;
    if (self.empty()) return false;
    if (!upd_apply(s, selfDir, U(self.filename()), engine, log, err)) {
        log_line("v" + s.version + " kurulamadı: " + err);
        const fs::path failed = update_root() / ("failed-" + s.version);
        fs::remove_all(failed, ec);
        fs::rename(dir, failed, ec);
        write_text(update_root() / "last-error.txt", s.version + "\n" + err + "\n");
        return false;
    }
    log_line("v" + s.version + " kuruldu (derleme " + s.runId + "):\n" + log);
    fs::remove_all(dir, ec);
    fs::remove(update_root() / "last-error.txt", ec);
    if (!relaunch) return true;
    std::vector<std::string> args = {U(self)};
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--updated") == 0) ++i;  // önceki işaret
        else args.push_back(argv[i]);
    args.push_back("--updated");
    args.push_back(s.version);
    if (spawn_detached(args, selfDir, data_file("update.log"), err) <= 0) {
        log_line("yeni sürüm başlatılamadı: " + err);
        return false;  // dosyalar zaten yeni; bu süreç eski kodla devam eder, sonraki açılış yenidir
    }
    return true;
}

bool upd_restart(std::string& err) {
    return spawn_detached({U(exe_path())}, exe_dir(), data_file("update.log"), err) > 0;
}

// ---------------------------------------------------------------- ağ

UpdEndpoints UpdEndpoints::from_env() {
    UpdEndpoints e;
    if (const char* v = std::getenv("PPL_UPDATE_BRIDGE"); v && *v) e.bridge = v;
    if (const char* v = std::getenv("PPL_UPDATE_API"); v && *v) e.api = v;
    if (const char* v = std::getenv("PPL_UPDATE_RAW"); v && *v) e.raw = v;
    return e;
}

UpdNet UpdNet::real() {
    UpdNet n;
    n.get = [](const std::string& u, const std::vector<std::string>& h) { return http_get(u, h); };
    n.post = [](const std::string& u, const std::string& b, const std::vector<std::string>& h) {
        return http_post(u, b, "application/json", h);
    };
    n.download = [](const std::string& u, const fs::path& dst, std::string& err, const std::atomic<bool>* cancel) {
        NetPolicy p;
        p.maxBytes = static_cast<std::size_t>(kMaxZip);
        return http_download(u, dst, "", err, cancel, &p);
    };
    return n;
}

namespace {

const std::vector<std::string> kGhHeaders = {"Accept: application/vnd.github+json", "X-GitHub-Api-Version: 2022-11-28"};

struct Found {
    std::string runId, sha, version;
    std::map<std::string, std::string> sums;
};

bool sleep_for(const UpdHooks& h, int seconds) {  // false: iptal
    for (int i = 0; i < seconds * 4; ++i) {
        if (h.cancel && h.cancel->load()) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    return !(h.cancel && h.cancel->load());
}

std::string version_at(const UpdNet& net, const UpdEndpoints& ep, const std::string& ref, std::string& err) {
    const HttpResult r = net.get(ep.raw + "/" + ep.repo + "/" + ref + "/launcher/src/launch.h", {});
    if (!r.ok()) return err = "sürüm okunamadı (HTTP " + std::to_string(r.status) + ")", "";
    const std::string v = upd_parse_version(r.body);
    if (v.empty()) err = "sürüm satırı bulunamadı";
    return v;
}

// Run'ı köprüden bağımsız olarak GitHub API'den doğrular; parmak izleri ve sürümü toplar.
bool verify_run(const UpdNet& net, const UpdEndpoints& ep, const std::string& platform, const std::string& id, Found& f,
                std::string& err) {
    for (char c : id)
        if (!std::isdigit(static_cast<unsigned char>(c))) return err = "run kimliği geçersiz", false;
    const std::string base = ep.api + "/repos/" + ep.repo + "/actions/runs/" + id;
    HttpResult r = net.get(base, kGhHeaders);
    if (!r.ok()) return err = "GitHub run okunamadı (HTTP " + std::to_string(r.status) + ")", false;
    Json run;
    if (!json_parse(r.body, run, &err)) return false;
    if (!upd_check_run(run, ep.repo, platform, err)) return false;
    f.runId = id;
    f.sha = run["head_sha"].str();
    r = net.get(base + "/jobs?per_page=50", kGhHeaders);
    if (!r.ok()) return err = "GitHub işleri okunamadı (HTTP " + std::to_string(r.status) + ")", false;
    Json jobs;
    if (!json_parse(r.body, jobs, &err)) return false;
    std::string pack;
    for (const Json& j : jobs["jobs"].a)
        if (j["name"].str() == "Package" && j["conclusion"].str() == "success") pack = std::to_string(static_cast<long long>(j["id"].num()));
    if (pack.empty() || pack == "0") return err = "Package işi yok", false;
    r = net.get(ep.api + "/repos/" + ep.repo + "/check-runs/" + pack + "/annotations?per_page=50", kGhHeaders);
    if (!r.ok()) return err = "parmak izleri okunamadı (HTTP " + std::to_string(r.status) + ")", false;
    f.sums = upd_parse_sums(r.body);
    std::vector<std::string> names;
    if (!upd_required_files(platform, f.sums, names, err)) return false;
    std::map<std::string, std::string> keep;
    for (const auto& n : names) keep[n] = f.sums[n];
    f.sums = keep;
    f.version = version_at(net, ep, f.sha, err);
    return !f.version.empty();
}

bool wait_game(const UpdHooks& h) {
    while (h.gameRunning && h.gameRunning())
        if (!sleep_for(h, 30)) return false;
    return true;
}

} // namespace

UpdStatus upd_run_once(const UpdNet& net, const UpdEndpoints& ep, const std::string& platform, const std::string& current,
                       const fs::path& root, const UpdHooks& h) {
    UpdStatus st;
    st.checkedAt = now_s();
    auto report = [&](UpdState s, const std::string& msg, int pct = -1) {
        st.state = s, st.msg = msg, st.percent = pct;
        if (h.report) h.report(st);
    };
    auto fail = [&](const std::string& msg) {
        report(UpdState::Failed, msg);
        return st;
    };
    if (platform.empty()) return fail("Bu sistem için hazır derleme yok (yalnızca Windows ve Linux x86_64).");
    report(UpdState::Checking, "Yeni sürüm denetleniyor...");
    std::string err;
    const std::string mainVer = version_at(net, ep, "main", err);
    if (mainVer.empty()) return fail("Sürüm denetlenemedi: " + err);
    if (upd_compare(mainVer, current) <= 0) {
        st.version = mainVer;
        report(UpdState::Latest, "Güncel: v" + std::string(current[0] == 'v' ? current.substr(1) : current));
        return st;
    }
    st.version = mainVer;
    if (upd_notify_only(platform)) {
        report(UpdState::Available, "v" + mainVer + " yayında. macOS'ta launcher kendini değiştirmez: yeni paketi indirme sayfasından al.");
        return st;
    }
    // Zaten hazırlanmış mı?
    StagedUpdate have;
    std::error_code ec;
    if (upd_read_stage(root / "staged", have, err) && upd_compare(have.version, mainVer) >= 0) {
        st.version = have.version;
        report(UpdState::Ready, "v" + have.version + " hazır. Launcher yeniden açılınca kurulur.");
        return st;
    }
    std::string lastErr;
    if (read_text(root / "last-error.txt", lastErr) && lastErr.rfind(mainVer + "\n", 0) == 0)
        return fail("v" + mainVer + " daha önce kurulamadı: " + lastErr.substr(mainVer.size() + 1));

    const std::string q = "?platform=" + platform;
    Found f;
    bool ok = false;
    HttpResult r = net.get(ep.bridge + "/latest" + q, {});
    if (r.ok()) {
        Json j;
        if (json_parse(r.body, j) && j["id"].type == Json::Num) {
            const std::string id = std::to_string(static_cast<long long>(j["id"].num()));
            ok = verify_run(net, ep, platform, id, f, err) && upd_compare(f.version, current) > 0;
        }
    }
    if (!ok) {  // hazır derleme yok ya da eski: sunucuda derleme başlat (ya da sürmekte olana katıl)
        if (!wait_game(h)) return fail("İptal edildi.");
        report(UpdState::Building, "v" + mainVer + " sunucuda derleniyor...", 0);
        r = net.post(ep.bridge + "/build", "{\"platform\":\"" + platform + "\"}", {"Origin: " + ep.origin});
        Json j;
        if (r.status == 429) return fail("Derleme sunucusu şu an meşgul ya da saatlik sınır doldu. Daha sonra yeniden denenecek.");
        if (r.status == 403) return fail("Derleme bu launcher'dan başlatılamadı. Sitedeki 'Canlı derleme' sayfasını kullan.");
        if (!r.ok() || !json_parse(r.body, j) || j["id"].type != Json::Num)
            return fail("Derleme başlatılamadı (HTTP " + std::to_string(r.status) + ").");
        const std::string id = std::to_string(static_cast<long long>(j["id"].num()));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(h.buildTimeoutMin);
        for (;;) {
            r = net.get(ep.bridge + "/build/" + id + q, {});
            Json b;
            if (r.ok() && json_parse(r.body, b)) {
                if (b["status"].str() == "completed") {
                    if (b["conclusion"].str() != "success") return fail("Sunucudaki derleme başarısız oldu. Bir sonraki denetimde yeniden denenecek.");
                    break;
                }
                report(UpdState::Building, "v" + mainVer + " sunucuda derleniyor...", static_cast<int>(b["percent"].num(0)));
            }
            if (std::chrono::steady_clock::now() > deadline) return fail("Derleme çok uzun sürdü. Daha sonra yeniden denenecek.");
            if (!sleep_for(h, h.pollSeconds)) return fail("İptal edildi.");
        }
        if (!verify_run(net, ep, platform, id, f, err)) return fail("Derleme doğrulanamadı: " + err);
        if (upd_compare(f.version, current) <= 0) return fail("Derlenen sürüm (v" + f.version + ") yeni değil.");
    }

    if (!wait_game(h)) return fail("İptal edildi.");
    st.version = f.version;
    report(UpdState::Downloading, "v" + f.version + " indiriliyor...", -1);
    fs::create_directories(root, ec);
    const fs::path zip = root / "download.zip";
    if (!net.download(ep.bridge + "/download/" + f.runId + q, zip, err, h.cancel)) {
        fs::remove(zip, ec);
        return fail("İndirilemedi: " + err);
    }
    report(UpdState::Downloading, "v" + f.version + " doğrulanıyor (SHA-256)...", -1);
    const fs::path tmp = root / "staged.new";
    fs::remove_all(tmp, ec);
    const bool ext = upd_zip_extract(zip, f.sums, tmp, err);
    fs::remove(zip, ec);
    StagedUpdate s;
    s.version = f.version, s.platform = platform, s.runId = f.runId, s.files = f.sums, s.dir = tmp;
    if (!ext || !upd_write_stage(tmp, s, err)) {
        fs::remove_all(tmp, ec);
        return fail("Doğrulama başarısız, güncelleme atıldı: " + err);
    }
    fs::remove_all(root / "staged", ec);
    fs::rename(tmp, root / "staged", ec);
    if (ec) return fail("Hazırlanamadı: " + ec.message());
    report(UpdState::Ready, "v" + f.version + " indirildi ve doğrulandı. Launcher yeniden açılınca kurulur.");
    return st;
}

int upd_cli_check() {
    UpdHooks h;
    h.pollSeconds = 15;
    h.report = [](const UpdStatus& s) { std::printf("%s\n", s.msg.c_str()), std::fflush(stdout); };
    const UpdStatus r = upd_run_once(UpdNet::real(), UpdEndpoints::from_env(), upd_platform(), kLauncherVersion, update_root(), h);
    return r.state == UpdState::Failed ? 1 : 0;
}

// ---------------------------------------------------------------- arka plan

void Updater::start(bool autoMode, std::function<bool()> gameRunning, std::function<void()> wake) {
    std::lock_guard<std::mutex> l(m_);
    if (th_.joinable()) return;
    auto_ = autoMode;
    gameRunning_ = std::move(gameRunning);
    wake_ = std::move(wake);
    load_locked();
    th_ = std::thread([this] { loop(); });
}

void Updater::load_state() {
    std::lock_guard<std::mutex> l(m_);
    load_locked();
}

void Updater::load_locked() {
    StagedUpdate s;
    std::string err;
    if (upd_read_stage(update_root() / "staged", s, err) && upd_compare(s.version, kLauncherVersion) > 0) {
        st_.state = UpdState::Ready, st_.version = s.version;
        st_.msg = "v" + s.version + " hazır. Launcher yeniden açılınca kurulur.";
    } else if (std::string e; read_text(update_root() / "last-error.txt", e)) {
        st_.state = UpdState::Failed;
        st_.msg = "Son güncelleme kurulamadı: " + e.substr(e.find('\n') + 1);
    }
}

void Updater::set_auto(bool on) {
    {
        std::lock_guard<std::mutex> l(m_);
        auto_ = on;
    }
    cv_.notify_all();
}

void Updater::check_now() {
    {
        std::lock_guard<std::mutex> l(m_);
        now_ = true;
    }
    cv_.notify_all();
}

void Updater::stop() {
    stop_ = true;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

UpdStatus Updater::status() const {
    std::lock_guard<std::mutex> l(m_);
    return st_;
}

bool Updater::staged(std::string& version) const {
    std::lock_guard<std::mutex> l(m_);
    if (st_.state != UpdState::Ready) return false;
    version = st_.version;
    return true;
}

void Updater::loop() {
    using namespace std::chrono;
    auto next = steady_clock::now() + seconds(20);  // açılış işleri bitsin
    for (;;) {
        bool manual = false;
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_until(l, next, [&] { return stop_.load() || now_ || (auto_ && steady_clock::now() >= next); });
            if (stop_) return;
            manual = now_;
            now_ = false;
            if (!manual && !auto_) {
                next = steady_clock::now() + hours(6);
                continue;
            }
            if (st_.state == UpdState::Ready && !manual) {  // hazır: yeniden açılış bekleniyor
                next = steady_clock::now() + hours(6);
                continue;
            }
        }
        UpdHooks h;
        h.cancel = &stop_;
        h.gameRunning = gameRunning_;
        h.report = [this](const UpdStatus& s) {
            {
                std::lock_guard<std::mutex> l(m_);
                st_ = s;
            }
            if (wake_) wake_();
        };
        const UpdStatus r = upd_run_once(UpdNet::real(), UpdEndpoints::from_env(), upd_platform(), kLauncherVersion,
                                         update_root(), h);
        if (stop_) return;
        h.report(r);
        log_line(r.msg);
        next = steady_clock::now() + (r.state == UpdState::Failed ? hours(1) : hours(6));
    }
}

} // namespace hl

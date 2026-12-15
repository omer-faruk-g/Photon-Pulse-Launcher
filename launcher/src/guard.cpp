// guard.cpp — guard.h.
#include "guard.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "json.h"

namespace hl {
namespace {

std::string key_of(const std::string& path) {
    std::string k = path;
    if (is_windows())
        for (char& c : k) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (c == '/') c = '\\';
        }
    return k;
}

int rank(const std::string& l) { return l == "malware" ? 2 : l == "suspicious" ? 1 : 0; }

// pplg'nin tek bir JSON satırı en çok bu kadar olabilir; daha uzunu bozuk sayılıp atılır (bellek şişmesin).
constexpr std::size_t kMaxLine = 1u << 20;

bool inside(const fs::path& base, const fs::path& p) {
    std::error_code e1, e2;
    const fs::path b = fs::weakly_canonical(fs::absolute(base, e1), e1);
    const fs::path q = fs::weakly_canonical(fs::absolute(p, e2), e2);
    if (e1 || e2 || b.empty() || q.empty()) return false;
    auto bi = b.begin(), qi = q.begin();
    for (; bi != b.end(); ++bi, ++qi) {
        if (bi->empty()) continue;  // sondaki ayırıcı
        if (qi == q.end() || key_of(U(*bi)) != key_of(U(*qi))) return false;
    }
    return true;
}

} // namespace

bool guard_within_targets(const std::vector<std::string>& targets, const std::string& path) {
    if (path.empty() || path.find_first_of("\r\n") != std::string::npos) return false;
    for (const std::string& t : targets)
        if (!t.empty() && inside(P(t), P(path))) return true;
    return false;
}

bool guard_path_actionable(const GuardReport& r, const std::string& path, std::string* why) {
    auto no = [&](const char* m) {
        if (why) *why = m;
        return false;
    };
    if (!guard_within_targets(r.targets, path)) return no("dosya tarama hedefinin dışında");
    std::error_code ec;
    const fs::file_status st = fs::symlink_status(P(path), ec);
    if (ec || !fs::exists(st)) return no("dosya artık yok");
    if (!fs::is_regular_file(st)) return no("sıradan bir dosya değil (sembolik bağ ya da klasör)");
    return true;
}

fs::path pplg_path() { return exe_dir() / (is_windows() ? "pplg.exe" : "pplg"); }

std::string guard_vt_url(const std::string& sha256) {
    if (sha256.size() != 64) return {};
    for (const char c : sha256)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return {};
    return "https://www.virustotal.com/gui/file/" + sha256;
}

void guard_apply_line(GuardReport& r, const std::string& line) {
    Json j;
    if (line.empty() || !json_parse(line, j) || j.type != Json::Obj) return;
    const std::string ev = j["ev"].str();
    if (ev == "start") {
        r.sum.rules = static_cast<int>(j["rules"].num());
    } else if (ev == "progress") {
        r.sum.files = static_cast<long long>(j["files"].num());
        r.sum.bytes = static_cast<long long>(j["bytes"].num());
        r.current = j["current"].str();
    } else if (ev == "phase") {
        r.phase = j["name"].str("yara");
    } else if (ev == "error") {
        const std::string p = j["path"].str();
        r.err = (p.empty() ? "" : p + ": ") + j["msg"].str();
    } else if (ev == "finding") {
        const std::string path = j["path"].str();
        if (path.empty()) return;
        // v6.4: hedef dışı yol (bozuk/sahte OS motoru çıktısı) karta dönüşmez; böylece Karantina/Sil'e de ulaşmaz.
        if (!r.targets.empty() && !guard_within_targets(r.targets, path)) return;
        GuardFinding* f = nullptr;
        for (GuardFinding& x : r.findings)
            if (key_of(x.path) == key_of(path)) f = &x;
        if (!f) {
            r.findings.push_back({});
            f = &r.findings.back();
            f->path = path;
        }
        const std::string lvl = j["level"].str("suspicious");
        if (rank(lvl) > rank(f->level)) f->level = lvl;
        if (f->sha256.empty()) f->sha256 = j["sha256"].str();
        if (j.has("threat")) f->threat = j["threat"].str();
        f->engines.push_back(j["engine"].str("yara"));
        f->score += static_cast<int>(j["score"].num());
        for (const Json& x : j["rules"].a) {
            GuardRule g;
            g.rule = x["rule"].str(), g.level = x["level"].str(), g.family = x["family"].str();
            g.tr = x["tr"].str(), g.en = x["en"].str(), g.inner = x["inner"].str();
            g.score = static_cast<int>(x["score"].num());
            f->rules.push_back(std::move(g));
        }
        // Zararlılar üstte, sonra şüpheliler (kararlı sıralama: bulunuş sırası korunur).
        std::stable_sort(r.findings.begin(), r.findings.end(),
                         [](const GuardFinding& a, const GuardFinding& b) { return rank(a.level) > rank(b.level); });
    } else if (ev == "info" && j["kind"].str() == "quarantine") {
        const std::string path = j["path"].str();
        if (path.empty() || r.downloaded.size() >= 200) return;
        if (!r.targets.empty() && !guard_within_targets(r.targets, path)) return;
        r.downloaded.emplace_back(path, j["origin"].str("bilinmiyor"));
    } else if (ev == "done") {
        GuardSummary& s = r.sum;
        s.files = static_cast<long long>(j["files"].num()), s.bytes = static_cast<long long>(j["bytes"].num());
        s.skipped = static_cast<long long>(j["skipped"].num()), s.notes = static_cast<long long>(j["notes"].num());
        s.errors = static_cast<long long>(j["errors"].num());
        s.malware = static_cast<int>(j["malware"].num()), s.suspicious = static_cast<int>(j["suspicious"].num());
        s.osEngine = j["osEngine"].str(), s.osNote = j["osNote"].str();
        s.osAvailable = j["osAvailable"].b, s.osRan = j["osRan"].b, s.cancelled = j["cancelled"].b;
        s.seconds = j["seconds"].num();
        s.done = true;
        r.current.clear();
    }
}

bool GuardScan::start(const std::vector<fs::path>& targets, bool osEngine, std::function<void()> wake) {
    if (running()) return false;
    if (th_.joinable()) th_.join();
    st_ = std::make_shared<State>();
    for (const fs::path& t : targets) st_->rep.targets.push_back(U(t));
    const fs::path exe = pplg_path();
    std::error_code ec;
    if (!fs::exists(exe, ec)) {
        st_->rep.err = "pplg bulunamadı: " + U(exe);
        return false;
    }
    st_->running = true;
    th_ = std::thread([st = st_, exe, targets, osEngine, wake] {
        const fs::path out = data_file("pplg-last.jsonl");
        std::error_code e2;
        fs::remove(out, e2);
        std::vector<std::string> argv = {U(exe), "scan"};
        if (!osEngine) argv.push_back("--no-os");
        argv.push_back("--");  // v6.4: bundan sonrası yalnızca yol ("-" ile başlayan klasör adı bayrak sanılmaz)
        for (const fs::path& t : targets) argv.push_back(U(t));
        std::string err;
        ProcHandle h = 0;
        spawn_detached(argv, data_dir(), out, err, false, &h);
        if (!h) {
            std::lock_guard<std::mutex> l(st->m);
            st->rep.err = "pplg başlatılamadı: " + err;
            st->running = false;
            if (wake) wake();
            return;
        }
        std::FILE* f = nullptr;
        std::string pending;
        int code = 0;
        bool finished = false;
        while (!finished) {
            if (st->stop) {
                kill_process(h);
                finished = true, code = -2;
            } else {
                finished = poll_process(h, code);
            }
            if (!f) f = std::fopen(U(out).c_str(), "rb");
            bool any = false;
            if (f) {
                char buf[8192];
                std::size_t n;
                while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) pending.append(buf, n), any = true;
                std::clearerr(f);
            }
            std::size_t nl;
            if (any) {
                std::lock_guard<std::mutex> l(st->m);
                while ((nl = pending.find('\n')) != std::string::npos) {
                    if (nl <= kMaxLine) guard_apply_line(st->rep, pending.substr(0, nl));
                    pending.erase(0, nl + 1);
                }
                if (pending.size() > kMaxLine) pending.clear();  // satır sonu gelmeyen dev satır atılır
            }
            if (any && wake) wake();
            if (!finished) std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
        if (f) std::fclose(f);
        {
            std::lock_guard<std::mutex> l(st->m);
            st->rep.exitCode = code;
            if (code == -2) st->rep.sum.cancelled = true, st->rep.sum.done = true;
            else if (!st->rep.sum.done && st->rep.err.empty()) st->rep.err = "pplg beklenmedik şekilde kapandı (kod " + std::to_string(code) + ")";
        }
        st->running = false;
        if (wake) wake();
    });
    return true;
}

void GuardScan::cancel() {
    if (st_) st_->stop = true;
    if (th_.joinable()) th_.join();
}

GuardReport GuardScan::snapshot() const {
    if (!st_) return {};
    std::lock_guard<std::mutex> l(st_->m);
    return st_->rep;
}

void GuardScan::set_state(const std::string& path, GuardFinding::State s) {
    if (!st_) return;
    std::lock_guard<std::mutex> l(st_->m);
    for (GuardFinding& f : st_->rep.findings)
        if (f.path == path) f.state = s;
}

} // namespace hl

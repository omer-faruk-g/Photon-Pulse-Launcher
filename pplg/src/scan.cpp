// scan.cpp — scan.h.
#include "scan.h"

#include <chrono>
#include <set>

#include "os_engine.h"
#include "report.h"
#include "sha256.h"
#include "zipwalk.h"

namespace pplg {
namespace {

int rank(const std::string& level) { return level == "malware" ? 3 : level == "suspicious" ? 2 : level == "note" ? 1 : 0; }

std::string hits_json(const Verdict& v) {
    std::string a = "[";
    for (std::size_t i = 0; i < v.hits.size(); ++i) {
        const RuleHit& h = v.hits[i].second;
        if (i) a += ",";
        a += JObj()
                 .str("rule", h.rule)
                 .str("level", h.level)
                 .str("family", h.family)
                 .str("tr", h.tr)
                 .str("en", h.en)
                 .integer("score", h.score)
                 .str("inner", v.hits[i].first)
                 .done();
    }
    return a + "]";
}

} // namespace

bool os_hit_acceptable(const std::string& path, const std::vector<fs::path>& targets) {
    if (path.empty() || path.find_first_of("\r\n") != std::string::npos) return false;
    const fs::path p = from_utf8(path);
    std::error_code ec;
    if (!p.is_absolute() || !fs::is_regular_file(fs::symlink_status(p, ec)) || ec) return false;
    for (const fs::path& t : targets)
        if (path_inside(t, p)) return true;
    return false;
}

Verdict scan_buffer(const YaraEngine& y, const std::string& data, const ScanOptions& opt, std::string& err) {
    Verdict v;
    std::set<std::string> seen;
    auto take = [&](const std::string& inner, const std::string& buf) {
        std::string e;
        const std::size_t slash = inner.find_last_of("/!");
        const std::string fname = lower(slash == std::string::npos ? inner : inner.substr(slash + 1));
        for (RuleHit& h : y.scan(buf, !inner.empty(), fname, opt.ruleTimeoutSec, e)) {
            if (!seen.insert(h.rule).second) continue;  // aynı kural yüz sınıfta eşleşse de bir kez sayılır
            v.hits.emplace_back(inner, std::move(h));
        }
        if (!e.empty() && err.empty()) err = e;
    };
    take("", data);
    if (looks_zip(data)) {
        ZipLimits lim;
        const ZipStatus st = zip_walk(data, lim, [&](const std::string& inner, const std::string& buf, int) { take(inner, buf); });
        v.zip = zip_status_name(st);
        if (st == ZipStatus::Bomb) {
            RuleHit h;
            h.rule = "PPLG_Zip_Bomb", h.level = "suspicious", h.family = "ZipBomb", h.score = 5;
            h.tr = "Arşiv açılınca aşırı büyüyor (zip bombası olabilir). İçi tam taranamadı.";
            h.en = "Archive expands abnormally (possible zip bomb). Not fully scanned.";
            v.hits.emplace_back("", h);
        }
    }
    for (const auto& p : v.hits) {
        if (p.second.level == "malware") v.level = "malware";
        else if (p.second.level == "suspicious") v.score += p.second.score;
    }
    if (v.level != "malware") v.level = v.score >= opt.suspiciousThreshold ? "suspicious" : v.score > 0 ? "note" : "clean";
    return v;
}

int run_scan(const ScanOptions& opt, const YaraEngine& y, const std::function<void(const std::string&)>& emit,
             const std::function<bool()>& cancelled) {
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    auto lastProgress = t0;
    long long files = 0, bytes = 0, skipped = 0, notes = 0, errors = 0;
    int malware = 0, suspicious = 0;
    bool stop = false;
    std::set<std::string> flagged;  // YARA'nın zararlı dediği yollar (OS motoru aynı dosyayı bulursa iki kez sayılmaz)

    auto one = [&](const fs::path& p) {
        if (stop) return;
        if (cancelled && cancelled()) return void(stop = true);
        if (static_cast<std::uint64_t>(files) >= opt.maxFiles) return void(stop = true);
        std::string data;
        if (!read_file(p, data, opt.maxFileBytes)) {
            ++skipped;
            return;
        }
        ++files, bytes += static_cast<long long>(data.size());
        // v7.0 macOS: internetten indirilmiş (Gatekeeper karantina işaretli) jar/arşivler için bilgi satırı. Tehdit
        // sayılmaz, puana eklenmez; launcher "kaynağı" sütununda gösterir. İşaret pplg tarafından silinmez.
        if (std::string qv; quarantine_attr(p, qv))
            emit(JObj().str("ev", "info").str("kind", "quarantine").str("path", to_utf8(p)).str("origin", quarantine_origin(qv)).done());
        std::string err;
        const Verdict v = scan_buffer(y, data, opt, err);
        if (!err.empty()) ++errors;
        if (v.level == "note") ++notes;
        if (rank(v.level) >= 2) {
            (v.level == "malware" ? malware : suspicious)++;
            if (v.level == "malware") flagged.insert(lower(to_utf8(p)));
            emit(JObj()
                     .str("ev", "finding")
                     .str("engine", "yara")
                     .str("path", to_utf8(p))
                     .str("sha256", sha256_hex(data))
                     .str("level", v.level)
                     .integer("score", v.score)
                     .str("zip", v.zip)
                     .raw("rules", hits_json(v))
                     .done());
        }
        const auto now = clock::now();
        if (now - lastProgress > std::chrono::milliseconds(250)) {
            lastProgress = now;
            emit(JObj().str("ev", "progress").integer("files", files).integer("bytes", bytes).str("current", to_utf8(p)).done());
        }
    };

    std::vector<fs::path> scanned;
    for (const fs::path& t : opt.targets) {
        std::error_code ec;
        const fs::file_status st = fs::symlink_status(t, ec);
        if (ec || !fs::exists(st)) {
            emit(JObj().str("ev", "error").str("path", to_utf8(t)).str("msg", "bulunamadi").done());
            continue;
        }
        scanned.push_back(t);
        if (fs::is_regular_file(st)) {
            one(t);
        } else if (fs::is_directory(st)) {
            // Sembolik bağlar izlenmez (klasör dışına çıkıp sonsuz döngüye girmesin); izin hatası olan klasör atlanır.
            fs::recursive_directory_iterator it(t, fs::directory_options::skip_permission_denied, ec), end;
            for (; !ec && it != end && !stop; it.increment(ec)) {
                const fs::file_status s = it->symlink_status(ec);
                if (!ec && fs::is_regular_file(s)) one(it->path());
                ec.clear();
            }
        }
    }

    std::string osEngine, osNote;
    bool osAvail = false, osRan = false;
    if (opt.osEngine && !stop && !scanned.empty()) {
        emit(JObj().str("ev", "phase").str("name", "os").done());
        const OsResult r = os_scan(scanned, cancelled);
        osEngine = r.engine, osNote = r.note, osAvail = r.available, osRan = r.ran;
        for (const OsHit& h : r.hits) {
            // v6.4: OS motorunun çıktısı metindir; Linux'ta dosya adı satır sonu içerebilir ve clamscan çıktısında sahte
            // "<yol>: X FOUND" satırı üretebilir. Launcher bulguyu Karantina/Sil'e bağladığından, tarama hedefi dışındaki
            // ya da sıradan dosya olmayan (sembolik bağ, klasör) her yol yok sayılır.
            if (!os_hit_acceptable(h.path, scanned)) {
                emit(JObj().str("ev", "error").str("path", h.path).str("msg", "OS motoru hedef disi yol bildirdi, yok sayildi").done());
                continue;
            }
            if (!flagged.count(lower(h.path))) ++malware;
            std::string sha, data;
            if (read_file(from_utf8(h.path), data, opt.maxFileBytes)) sha = sha256_hex(data);
            emit(JObj()
                     .str("ev", "finding")
                     .str("engine", r.engine)
                     .str("path", h.path)
                     .str("sha256", sha)
                     .str("level", "malware")
                     .str("threat", h.threat)
                     .done());
        }
        if (r.note == "iptal") stop = true;
    }
    const double secs = std::chrono::duration<double>(clock::now() - t0).count();
    emit(JObj()
             .str("ev", "done")
             .integer("files", files)
             .integer("bytes", bytes)
             .integer("skipped", skipped)
             .integer("notes", notes)
             .integer("errors", errors)
             .integer("malware", malware)
             .integer("suspicious", suspicious)
             .str("osEngine", osEngine)
             .boolean("osAvailable", osAvail)
             .boolean("osRan", osRan)
             .str("osNote", osNote)
             .boolean("cancelled", stop && cancelled && cancelled())
             .num("seconds", secs)
             .done());
    return malware ? kMalware : suspicious ? kSuspicious : kClean;
}

} // namespace pplg

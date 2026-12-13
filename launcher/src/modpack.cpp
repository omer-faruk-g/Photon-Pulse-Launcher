// modpack.cpp — kilitli modpack doğrulama ve onarım.
#include "modpack.h"

#include <algorithm>
#include <cctype>
#include <set>

#include "json.h"
#include "secure.h"
#include "sha256.h"

namespace hl {
namespace {

struct Entry {
    std::string path, sha;
    std::uintmax_t size = 0;
    bool seed = false;  // mod her açılışta yeniden yazıyor: yalnızca eksikse geri yazılır
};

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

fs::path pack_dir(const fs::path& game) { return game / "hybridengine" / "modpack"; }

bool load(const fs::path& game, std::vector<Entry>& out, std::string& err) {
    std::string text;
    if (!read_text(pack_dir(game) / "manifest.json", text)) return false;
    Json j;
    if (!json_parse(text, j, &err)) {
        err = "manifest.json bozuk: " + err;
        return false;
    }
    for (const Json& f : j["files"].a) {
        Entry e{f["path"].str(), lower(f["sha256"].str()), static_cast<std::uintmax_t>(f["size"].num(-1)),
                f["seed"].type == Json::Bool && f["seed"].b};
        // Manifest oyun klasörü dışına yazdıramaz.
        // v6.2: \\sunucu, \\Windows (kök göreli), C:, "..", aygıt adları ve kontrol karakterleri de reddedilir.
        if (!safe_rel_path(e.path) || e.path.find("..") != std::string::npos) {
            err = "manifest gecersiz yol: " + e.path;
            return false;
        }
        out.push_back(std::move(e));
    }
    return true;
}

bool matches(const fs::path& p, const Entry& e) {
    std::error_code ec;
    if (e.seed) return fs::is_regular_file(p, ec);
    if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) != e.size || ec) return false;
    return sha256_file(p) == e.sha;
}

std::set<std::string> allowed_jars(const std::vector<Entry>& es) {
    std::set<std::string> s;
    for (const auto& e : es)
        if (e.path.rfind("mods/", 0) == 0) s.insert(lower(e.path.substr(5)));
    return s;
}

// Launcher'ın mod klasöründen eşitlediği kullanıcı jar'ları (modscan.h): "ppl-user-" önekli ve mods/.ppl_synced'de.
std::set<std::string> synced_jars(const fs::path& mods) {
    std::set<std::string> s;
    std::string text;
    if (!read_text(mods / ".ppl_synced", text)) return s;
    std::size_t a = 0;
    for (std::size_t e; a < text.size(); a = e + 1) {
        e = text.find('\n', a);
        if (e == std::string::npos) e = text.size();
        std::string l = lower(text.substr(a, e - a));
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.rfind("ppl-user-", 0) == 0) s.insert(l);
    }
    return s;
}

std::vector<fs::path> extra_jars(const fs::path& game, const std::set<std::string>& allowed) {
    std::vector<fs::path> out;
    std::error_code ec;
    const std::set<std::string> user = synced_jars(game / "mods");
    for (const auto& d : fs::directory_iterator(game / "mods", ec)) {
        const fs::path& p = d.path();
        const std::string n = lower(U(p.filename()));
        if (d.is_regular_file(ec) && lower(U(p.extension())) == ".jar" && !allowed.count(n) && !user.count(n))
            out.push_back(p);
    }
    return out;
}

} // namespace

PackStatus modpack_verify(const fs::path& game) {
    PackStatus st;
    std::vector<Entry> es;
    if (!load(game, es, st.err)) return st;
    st.hasManifest = true;
    st.total = static_cast<int>(es.size());
    for (const auto& e : es) {
        const fs::path p = game / P(e.path);
        std::error_code ec;
        if (!fs::exists(p, ec)) {
            st.missing++, st.bad.push_back("eksik: " + e.path);
        } else if (!matches(p, e)) {
            st.changed++, st.bad.push_back("degismis: " + e.path);
        } else {
            st.ok++;
        }
    }
    for (const auto& p : extra_jars(game, allowed_jars(es))) st.extra++, st.bad.push_back("fazla: mods/" + U(p.filename()));
    return st;
}

bool modpack_repair(const fs::path& game, PackStatus& st, std::string& err) {
    std::vector<Entry> es;
    if (!load(game, es, err)) {
        if (err.empty()) err = "manifest yok (tools/install.ps1 calistirilmamis)";
        return false;
    }
    const fs::path files = pack_dir(game) / "files";
    for (const auto& e : es) {
        const fs::path dst = game / P(e.path);
        if (!path_within(game, dst)) {  // v6.2: oyun klasöründeki sembolik bağ dışarıya yazdıramaz
            err = "manifest yolu oyun klasorunun disina cikiyor: " + e.path;
            return false;
        }
        if (matches(dst, e)) continue;
        const fs::path src = files / P(e.path);
        if (!matches(src, e)) {
            err = "paket kopyasi bozuk/eksik: " + e.path;
            return false;
        }
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            err = "yazilamadi (oyun acik mi?): " + e.path + " — " + ec.message();
            return false;
        }
    }
    const fs::path off = game / "mods" / ".hybrid_disabled";
    for (const auto& p : extra_jars(game, allowed_jars(es))) {
        std::error_code ec;
        fs::create_directories(off, ec);
        fs::rename(p, off / p.filename(), ec);
        if (ec) {
            err = "tasinamadi: " + U(p.filename()) + " — " + ec.message();
            return false;
        }
    }
    st = modpack_verify(game);
    if (!st.clean()) {
        err = "onarimdan sonra hala temiz degil: " + modpack_summary(st);
        return false;
    }
    return true;
}

std::string modpack_summary(const PackStatus& st) {
    if (!st.err.empty()) return st.err;
    if (!st.hasManifest) return "kilit kurulu degil";
    if (st.clean()) return "kilitli " + std::to_string(st.ok) + "/" + std::to_string(st.total);
    return "eksik " + std::to_string(st.missing) + ", degismis " + std::to_string(st.changed) + ", fazla " +
           std::to_string(st.extra) + " (" + std::to_string(st.ok) + "/" + std::to_string(st.total) + ")";
}

} // namespace hl

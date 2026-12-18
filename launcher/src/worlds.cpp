// worlds.cpp — bkz. worlds.h
#include "worlds.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <fstream>

#include "mrpack.h"  // zip_write
#include "secure.h"
#include "stb_image.h"  // yalnızca zlib çözücü
#include "zipread.h"

namespace hl {
namespace {

// ---- NBT (yalnızca okunan alanlar; diğer etiketler atlanır) ----
struct Nbt {
    const std::string& d;
    std::size_t o = 0;
    bool bad = false;
    explicit Nbt(const std::string& s) : d(s) {}
    bool need(std::size_t n) {
        if (o + n > d.size()) bad = true;
        return !bad;
    }
    std::uint64_t be(int n) {
        if (!need(static_cast<std::size_t>(n))) return 0;
        std::uint64_t v = 0;
        for (int i = 0; i < n; ++i) v = v << 8 | static_cast<unsigned char>(d[o++]);
        return v;
    }
    std::string str() {
        const std::size_t n = static_cast<std::size_t>(be(2));
        if (!need(n)) return "";
        std::string s = d.substr(o, n);
        o += n;
        return s;
    }
    void skip(int type, int depth) {
        if (bad || depth > 64) return void(bad = true);
        switch (type) {
        case 1: o += 1; break;
        case 2: o += 2; break;
        case 3: case 5: o += 4; break;
        case 4: case 6: o += 8; break;
        case 7: o += static_cast<std::size_t>(be(4)); break;
        case 8: str(); break;
        case 9: {
            const int t = static_cast<int>(be(1));
            const std::uint64_t n = be(4);
            if (n > d.size()) return void(bad = true);
            for (std::uint64_t i = 0; i < n && !bad; ++i) skip(t, depth + 1);
            break;
        }
        case 10:
            for (;;) {
                const int t = static_cast<int>(be(1));
                if (bad || t == 0) break;
                str();
                skip(t, depth + 1);
            }
            break;
        case 11: o += static_cast<std::size_t>(be(4)) * 4; break;
        case 12: o += static_cast<std::size_t>(be(4)) * 8; break;
        default: bad = true;
        }
        if (o > d.size()) bad = true;
    }
};

bool gunzip(const std::string& gz, std::string& out) {
    if (gz.size() < 18 || static_cast<unsigned char>(gz[0]) != 0x1f || static_cast<unsigned char>(gz[1]) != 0x8b || gz[2] != 8) {
        out = gz;  // bazı araçlar sıkıştırmasız yazar
        return !gz.empty() && gz[0] == 10;
    }
    const int flg = static_cast<unsigned char>(gz[3]);
    std::size_t o = 10;
    if (flg & 4) o += 2 + (static_cast<unsigned char>(gz[o]) | static_cast<unsigned char>(gz[o + 1]) << 8);
    if (flg & 8) o = gz.find('\0', o) + 1;
    if (flg & 16) o = gz.find('\0', o) + 1;
    if (flg & 2) o += 2;
    if (o == 0 || o >= gz.size()) return false;
    const std::size_t isize = static_cast<unsigned char>(gz[gz.size() - 4]) | static_cast<unsigned char>(gz[gz.size() - 3]) << 8 |
                              static_cast<unsigned char>(gz[gz.size() - 2]) << 16 | static_cast<std::size_t>(static_cast<unsigned char>(gz[gz.size() - 1])) << 24;
    if (isize == 0 || isize > (64u << 20)) return false;
    out.assign(isize, '\0');
    const int n = stbi_zlib_decode_noheader_buffer(&out[0], static_cast<int>(isize), gz.data() + o, static_cast<int>(gz.size() - o));
    return n == static_cast<int>(isize);
}

long long dir_bytes(const fs::path& d) {
    long long n = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(d, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_regular_file(ec) && !it->is_symlink(ec)) n += static_cast<long long>(it->file_size(ec));
    }
    return n;
}

std::string stamp() {
    const std::time_t t = std::time(nullptr);
    char b[32];
    std::strftime(b, sizeof(b), "%Y%m%d-%H%M%S", std::localtime(&t));
    return b;
}

std::string safe_part(const std::string& s) {
    std::string o;
    for (unsigned char c : s) o += (std::isalnum(c) || c == '-' || c == '_') ? static_cast<char>(c) : '_';
    return o.empty() ? "dunya" : o.substr(0, 40);
}

std::string free_name(const fs::path& dir, const std::string& base) {
    std::error_code ec;
    std::string pick = base;
    for (int n = 2; fs::exists(dir / P(pick), ec) && n < 1000; ++n) pick = base + " (" + std::to_string(n) + ")";
    return pick;
}

} // namespace

bool level_dat_parse(const std::string& gz, WorldInfo& w) {
    std::string raw;
    if (!gunzip(gz, raw)) return false;
    Nbt n(raw);
    if (n.be(1) != 10) return false;
    n.str();  // kök adı
    for (;;) {  // kök bileşen
        const int t = static_cast<int>(n.be(1));
        if (n.bad || t == 0) break;
        const std::string key = n.str();
        if (key != "Data" || t != 10) {
            n.skip(t, 1);
            continue;
        }
        for (;;) {
            const int u = static_cast<int>(n.be(1));
            if (n.bad || u == 0) break;
            const std::string k = n.str();
            if (k == "LevelName" && u == 8) w.name = n.str();
            else if (k == "LastPlayed" && u == 4) w.lastPlayed = static_cast<long long>(n.be(8));
            else if (k == "GameType" && u == 3) w.gameType = static_cast<int>(static_cast<std::int32_t>(n.be(4)));
            else if (k == "hardcore" && u == 1) w.hardcore = n.be(1) != 0;
            else if (k == "Version" && u == 10) {
                for (;;) {
                    const int v = static_cast<int>(n.be(1));
                    if (n.bad || v == 0) break;
                    const std::string vk = n.str();
                    if (vk == "Name" && v == 8) w.version = n.str();
                    else n.skip(v, 3);
                }
            } else n.skip(u, 2);
        }
        break;
    }
    return !n.bad;
}

std::vector<WorldInfo> worlds_list(const fs::path& gameDir, bool withSize) {
    std::vector<WorldInfo> v;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(gameDir / "saves", ec)) {
        if (!e.is_directory(ec) || e.is_symlink(ec)) continue;
        std::string gz;
        if (!read_text(e.path() / "level.dat", gz)) continue;
        WorldInfo w;
        w.folder = U(e.path().filename());
        w.dir = e.path();
        if (!level_dat_parse(gz, w)) w.name = w.folder + " (level.dat okunamadı)";
        if (w.name.empty()) w.name = w.folder;
        if (withSize) w.bytes = dir_bytes(e.path());
        v.push_back(std::move(w));
    }
    std::sort(v.begin(), v.end(), [](const WorldInfo& a, const WorldInfo& b) { return a.lastPlayed > b.lastPlayed; });
    return v;
}

bool world_backup(const WorldInfo& w, const fs::path& outDir, const std::string& prefix, fs::path& out, std::string& err) {
    std::vector<ZipEntry> ents;
    std::error_code ec;
    long long total = 0;
    for (auto it = fs::recursive_directory_iterator(w.dir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) return err = "dünya okunamadı: " + ec.message(), false;
        if (!it->is_regular_file(ec) || it->is_symlink(ec)) continue;
        const std::string rel = U(fs::relative(it->path(), w.dir, ec));
        if (rel == "session.lock") continue;  // oyun açıkken kilitli
        std::string name = w.folder + "/" + rel;
        std::replace(name.begin(), name.end(), '\\', '/');
        total += static_cast<long long>(it->file_size(ec));
        ents.push_back({name, it->path(), {}});
    }
    if (total > 3800ll * 1024 * 1024) return err = "dünya 3,8 GB'tan büyük, zip'e sığmaz (klasörü elle kopyala)", false;
    fs::create_directories(outDir, ec);
    out = outDir / (safe_part(prefix) + "-" + safe_part(w.folder) + "-" + stamp() + ".zip");
    return zip_write(out, ents, err);
}

bool world_trash(const fs::path& gameDir, const WorldInfo& w, fs::path& moved, std::string& err) {
    std::error_code ec;
    const fs::path trash = gameDir / ".ppl_trash";
    fs::create_directories(trash, ec);
    moved = trash / P(w.folder + "-" + stamp());
    if (!path_within(gameDir / "saves", w.dir)) return err = "dünya saves klasöründe değil", false;
    fs::rename(w.dir, moved, ec);
    if (ec) return err = "taşınamadı (oyun açık mı?): " + ec.message(), false;
    return true;
}

bool world_restore(const fs::path& zip, const fs::path& savesDir, std::string& folder, std::string& err) {
    ZipReader z;
    if (!z.open_file(zip, err, 3900ull << 20)) return false;
    std::string root;
    for (const std::string& n : z.names()) {
        if (!zip_safe_name(n)) return err = "yedekte güvensiz yol: " + n, false;
        const std::string r = n.substr(0, n.find('/'));
        if (n.find('/') == std::string::npos || (!root.empty() && r != root)) return err = "yedek tek bir dünya klasörü içermeli", false;
        root = r;
    }
    if (root.empty() || !z.has(root + "/level.dat")) return err = "yedekte level.dat yok", false;
    std::error_code ec;
    folder = free_name(savesDir, root);
    const fs::path dst = savesDir / P(folder);
    for (const std::string& n : z.names()) {
        std::string data;
        if (!z.read(n, data, 0xffffffffu)) return err = "yedekten okunamadı: " + n, false;
        const fs::path p = dst / P(n.substr(root.size() + 1));
        if (!path_within(dst, p)) return err = "güvensiz yol: " + n, false;
        fs::create_directories(p.parent_path(), ec);
        if (!write_text(p, data)) return err = "yazılamadı: " + U(p), false;
    }
    return true;
}

std::vector<fs::path> world_backups(const fs::path& dir) {
    std::vector<fs::path> v;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file(ec) && e.path().extension() == ".zip") v.push_back(e.path());
    std::sort(v.begin(), v.end(), [](const fs::path& a, const fs::path& b) { return a.filename() > b.filename(); });
    return v;
}

bool world_copy(const WorldInfo& w, const fs::path& toSaves, std::string& folder, std::string& err) {
    std::error_code ec;
    fs::create_directories(toSaves, ec);
    folder = free_name(toSaves, w.folder);
    fs::copy(w.dir, toSaves / P(folder), fs::copy_options::recursive, ec);
    if (ec) return err = "kopyalanamadı: " + ec.message(), false;
    fs::remove(toSaves / P(folder) / "session.lock", ec);
    return true;
}

std::vector<Shot> screenshots_list(const std::vector<fs::path>& dirs) {
    std::vector<Shot> v;
    std::error_code ec;
    for (const auto& g : dirs)
        for (const auto& e : fs::directory_iterator(g / "screenshots", ec)) {
            std::string ext = U(e.path().extension());
            for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!e.is_regular_file(ec) || (ext != ".png" && ext != ".jpg")) continue;
            Shot s;
            s.path = e.path();
            s.bytes = static_cast<long long>(e.file_size(ec));
            const auto ft = e.last_write_time(ec);
            s.mtime = std::chrono::duration_cast<std::chrono::seconds>(ft.time_since_epoch()).count();
            v.push_back(s);
        }
    std::sort(v.begin(), v.end(), [](const Shot& a, const Shot& b) { return a.mtime > b.mtime; });
    return v;
}

} // namespace hl

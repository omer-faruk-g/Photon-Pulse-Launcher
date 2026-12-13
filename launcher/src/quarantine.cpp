// quarantine.cpp — quarantine.h.
#include "quarantine.h"

#include <chrono>
#include <fstream>
#include <random>

#include "json.h"

namespace hl {
namespace {

constexpr unsigned char kKey[16] = {0x50, 0x50, 0x4C, 0x47, 0x9E, 0x37, 0xC1, 0x5A, 0x2D, 0xB4, 0x71, 0x0F, 0xE8, 0x63, 0x95, 0xAA};
constexpr std::uintmax_t kMaxBytes = 1ull << 30;

// src -> dst, her bayt anahtarla XOR'lanır (simetrik: aynı işlem geri çevirir).
bool xor_copy(const fs::path& src, const fs::path& dst, std::string& err) {
    std::ifstream in(src, std::ios::binary);
    if (!in) return err = "dosya açılamadı: " + U(src), false;
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out) return err = "yazılamadı: " + U(dst), false;
    char buf[1 << 16];
    std::uint64_t pos = 0;
    while (in) {
        in.read(buf, sizeof(buf));
        const std::streamsize n = in.gcount();
        for (std::streamsize i = 0; i < n; ++i, ++pos) buf[i] = static_cast<char>(buf[i] ^ kKey[pos & 15]);
        out.write(buf, n);
    }
    out.close();
    if (!out) return err = "yazma hatası: " + U(dst), false;
    return true;
}

std::vector<QEntry> load(const fs::path& dir) {
    std::vector<QEntry> v;
    std::string text;
    Json j;
    if (!read_text(dir / "index.json", text) || !json_parse(text, j)) return v;
    for (const Json& e : j["items"].a) {
        QEntry q;
        q.id = e["id"].str(), q.orig = e["orig"].str(), q.sha256 = e["sha256"].str();
        q.threat = e["threat"].str(), q.level = e["level"].str();
        q.size = static_cast<long long>(e["size"].num()), q.at = static_cast<long long>(e["at"].num());
        // Kimlik yalnızca onaltılık olabilir (index.json elle bozulsa da klasör dışına çıkılmasın).
        bool ok = q.id.size() == 32;
        for (char c : q.id) ok &= (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (ok) v.push_back(q);
    }
    return v;
}

bool save(const fs::path& dir, const std::vector<QEntry>& v) {
    std::string s = "{\n  \"items\": [";
    for (std::size_t i = 0; i < v.size(); ++i) {
        const QEntry& q = v[i];
        s += std::string(i ? "," : "") + "\n    {\"id\": \"" + q.id + "\", \"orig\": \"" + json_escape(q.orig) + "\", \"sha256\": \"" +
             json_escape(q.sha256) + "\", \"threat\": \"" + json_escape(q.threat) + "\", \"level\": \"" + json_escape(q.level) +
             "\", \"size\": " + std::to_string(q.size) + ", \"at\": " + std::to_string(q.at) + "}";
    }
    return write_text(dir / "index.json", s + "\n  ]\n}\n");
}

std::string new_id() {
    std::random_device rd;
    static const char* x = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < 32; ++i) s += x[rd() & 15];
    return s;
}

} // namespace

fs::path quarantine_dir() {
    const fs::path d = data_dir() / "quarantine";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

std::vector<QEntry> quarantine_list(const fs::path& dir) { return load(dir); }

bool quarantine_add(const fs::path& src, const std::string& sha256, const std::string& threat, const std::string& level,
                    std::string& id, std::string& err, const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(src, ec))) return err = "dosya değil: " + U(src), false;
    const std::uintmax_t size = fs::file_size(src, ec);
    if (ec || size > kMaxBytes) return err = "dosya çok büyük ya da okunamıyor", false;
    fs::create_directories(dir, ec);
    id = new_id();
    const fs::path dst = dir / (id + ".pplq");
    if (!xor_copy(src, dst, err)) return fs::remove(dst, ec), false;
    fs::remove(src, ec);
    if (ec) {
        fs::remove(dst, ec);
        return err = "asıl dosya silinemedi (kullanımda olabilir)", false;
    }
    std::vector<QEntry> v = load(dir);
    QEntry q;
    q.id = id, q.orig = U(fs::absolute(src, ec)), q.sha256 = sha256, q.threat = threat, q.level = level;
    q.size = static_cast<long long>(size);
    q.at = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    v.push_back(q);
    if (!save(dir, v)) return err = "karantina listesi yazılamadı", false;
    return true;
}

bool quarantine_restore(const std::string& id, std::string& err, const fs::path& dir) {
    std::vector<QEntry> v = load(dir);
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i].id != id) continue;
        const fs::path orig = P(v[i].orig);
        std::error_code ec;
        if (fs::exists(orig, ec)) return err = "aynı adda dosya var: " + v[i].orig, false;
        fs::create_directories(orig.parent_path(), ec);
        if (!xor_copy(dir / (id + ".pplq"), orig, err)) return fs::remove(orig, ec), false;
        fs::remove(dir / (id + ".pplq"), ec);
        v.erase(v.begin() + static_cast<long>(i));
        return save(dir, v) || (err = "karantina listesi yazılamadı", false);
    }
    return err = "karantinada yok", false;
}

bool quarantine_remove(const std::string& id, std::string& err, const fs::path& dir) {
    std::vector<QEntry> v = load(dir);
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i].id != id) continue;
        std::error_code ec;
        fs::remove(dir / (id + ".pplq"), ec);
        v.erase(v.begin() + static_cast<long>(i));
        return save(dir, v) || (err = "karantina listesi yazılamadı", false);
    }
    return err = "karantinada yok", false;
}

} // namespace hl

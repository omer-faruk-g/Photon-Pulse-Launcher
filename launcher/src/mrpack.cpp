// mrpack.cpp — bkz. mrpack.h
#include "mrpack.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <ctime>
#include <fstream>
#include <map>
#include <set>

#include "json.h"
#include "sha256.h"
#include "sha512.h"

namespace hl {

namespace {

const std::array<std::uint32_t, 256>& crc_table() {
    static const std::array<std::uint32_t, 256> t = [] {
        std::array<std::uint32_t, 256> r{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            r[i] = c;
        }
        return r;
    }();
    return t;
}

void put16(std::string& o, unsigned v) { o.push_back(char(v & 0xFF)), o.push_back(char((v >> 8) & 0xFF)); }
void put32(std::string& o, std::uint32_t v) { put16(o, v & 0xFFFF), put16(o, v >> 16); }

bool read_all(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !f.bad();
}

constexpr std::uint64_t kZipMax = 0xFFFFFFF0ull;  // Zip64 yok: tek dosya ve toplam 4 GB altı

} // namespace

std::uint32_t crc32_update(std::uint32_t crc, const void* data, std::size_t len) {
    const auto* p = static_cast<const unsigned char*>(data);
    crc = ~crc;
    for (std::size_t i = 0; i < len; ++i) crc = crc_table()[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

bool zip_write(const fs::path& out, const std::vector<ZipEntry>& entries, std::string& err) {
    if (entries.size() > 0xFFFF) return err = "zip: çok fazla dosya", false;
    const fs::path tmp = out.string() + ".part";
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return err = "zip yazılamadı: " + U(tmp), false;
    std::string central;
    std::uint64_t off = 0;
    for (const auto& e : entries) {
        std::string data;
        if (!e.file.empty() && !read_all(e.file, data)) return err = "okunamadı: " + U(e.file), false;
        const std::string& d = e.file.empty() ? e.data : data;
        if (e.name.empty() || e.name.size() > 0xFFFF || off + d.size() + 512 > kZipMax)
            return err = "zip: dosya çok büyük ya da adı geçersiz: " + e.name, false;
        const std::uint32_t crc = crc32_update(0, d.data(), d.size());
        std::string h;
        put32(h, 0x04034b50), put16(h, 20), put16(h, 0x0800), put16(h, 0), put16(h, 0), put16(h, 0x21);  // 1980-01-01
        put32(h, crc), put32(h, std::uint32_t(d.size())), put32(h, std::uint32_t(d.size()));
        put16(h, unsigned(e.name.size())), put16(h, 0);
        h += e.name;
        put32(central, 0x02014b50), put16(central, 20), put16(central, 20), put16(central, 0x0800), put16(central, 0);
        put16(central, 0), put16(central, 0x21), put32(central, crc), put32(central, std::uint32_t(d.size()));
        put32(central, std::uint32_t(d.size())), put16(central, unsigned(e.name.size())), put16(central, 0);
        put16(central, 0), put16(central, 0), put16(central, 0), put32(central, 0), put32(central, std::uint32_t(off));
        central += e.name;
        f.write(h.data(), std::streamsize(h.size()));
        f.write(d.data(), std::streamsize(d.size()));
        off += h.size() + d.size();
    }
    std::string end;
    put32(end, 0x06054b50), put16(end, 0), put16(end, 0), put16(end, unsigned(entries.size()));
    put16(end, unsigned(entries.size())), put32(end, std::uint32_t(central.size())), put32(end, std::uint32_t(off));
    put16(end, 0);
    f.write(central.data(), std::streamsize(central.size()));
    f.write(end.data(), std::streamsize(end.size()));
    f.close();
    if (!f) return err = "zip yazılamadı: " + U(tmp), false;
    std::error_code ec;
    fs::rename(tmp, out, ec);
    if (ec) return fs::remove(tmp, ec), err = "zip taşınamadı: " + U(out), false;
    return true;
}

bool pack_version_info(const fs::path& mcDir, const std::string& versionId, PackVersion& out, std::string& err) {
    std::string text;
    const fs::path p = mcDir / "versions" / P(versionId) / P(versionId + ".json");
    if (!read_text(p, text)) return err = "Sürüm profili yok (önce bu kategoriyle bir kez OYNA): " + versionId, false;
    Json j;
    if (!json_parse(text, j, &err)) return err = "Sürüm profili okunamadı: " + err, false;
    out = {};
    out.mc = j["inheritsFrom"].str(j["id"].str(versionId));
    for (const auto& lib : j["libraries"].a) {
        const std::string n = lib["name"].str();
        // Düzleştirilmiş profil (TLauncher "sj"): inheritsFrom yok, kimlik sürüm değildir; gerçek sürüm intermediary'de.
        const std::string inter = "net.fabricmc:intermediary:";
        if (j["inheritsFrom"].str().empty() && n.rfind(inter, 0) == 0) out.mc = n.substr(inter.size());
        for (const auto& [prefix, key] : {std::pair<std::string, std::string>{"net.fabricmc:fabric-loader:", "fabric-loader"},
                                          {"org.quiltmc:quilt-loader:", "quilt-loader"}})
            if (n.rfind(prefix, 0) == 0) out.loaderKey = key, out.loaderVer = n.substr(prefix.size());
    }
    if (out.mc.empty()) return err = "Sürüm profilinde Minecraft sürümü yok", false;
    return true;
}

std::string mrpack_index_json(const std::string& name, const std::string& versionId, const PackVersion& v,
                              const std::vector<PackFile>& files) {
    std::string s = "{\n  \"formatVersion\": 1,\n  \"game\": \"minecraft\",\n  \"versionId\": \"" + json_escape(versionId) +
                    "\",\n  \"name\": \"" + json_escape(name) + "\",\n  \"summary\": \"Photon Pulse Launcher " +
                    std::string(kLauncherVersion) + "\",\n  \"files\": [";
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto& f = files[i];
        s += std::string(i ? "," : "") + "\n    {\"path\": \"" + json_escape(f.path) + "\", \"hashes\": {\"sha1\": \"" + f.sha1 +
             "\", \"sha512\": \"" + f.sha512 + "\"}, \"env\": {\"client\": \"required\", \"server\": \"unsupported\"}, " +
             "\"downloads\": [\"" + json_escape(f.url) + "\"], \"fileSize\": " + std::to_string(f.size) + "}";
    }
    s += std::string(files.empty() ? "" : "\n  ") + "],\n  \"dependencies\": {\"minecraft\": \"" + json_escape(v.mc) + "\"";
    if (!v.loaderKey.empty()) s += ", \"" + v.loaderKey + "\": \"" + json_escape(v.loaderVer) + "\"";
    return s + "}\n}\n";
}

bool mrpack_parse_known(const std::string& resp, const std::string& path, const std::string& sha512, PackFile& out) {
    Json j;
    if (!json_parse(resp, j) || j.type != Json::Obj) return false;
    const Json& ver = j[sha512.c_str()];
    for (const auto& f : ver["files"].a) {
        if (f["hashes"]["sha512"].str() != sha512) continue;
        const std::string url = f["url"].str(), sha1 = f["hashes"]["sha1"].str();
        if (url.rfind("https://cdn.modrinth.com/", 0) != 0 || sha1.size() != 40) return false;
        out = {path, sha1, sha512, url, static_cast<long long>(f["size"].num())};
        return out.size > 0;
    }
    return false;
}

std::string mrpack_safe_name(const std::string& name) {
    std::string s;
    for (unsigned char ch : name) s.push_back(std::isalnum(ch) || ch == '-' || ch == '_' ? char(ch) : (ch == ' ' ? '-' : '\0'));
    s.erase(std::remove(s.begin(), s.end(), '\0'), s.end());
    return s.empty() ? "kategori" : s.substr(0, 40);
}

bool mrpack_export(const Config& c, const fs::path& userDir, const PackPost& post, Job& j, PackResult& r) {
    const LaunchTarget t = active_target(c);
    const Category* cat = category_active(c);
    const std::string name = cat ? cat->name : "PPL";
    PackVersion v;
    j.stage("Sürüm profili okunuyor");
    if (!pack_version_info(P(c.mcDir), t.versionId, v, r.err)) return false;
    const fs::path game = P(t.gameDir);

    // Jar'lar: oyun profilinin mods/ klasörü + kategori mod klasörü (aynı dosya bir kez, SHA-512 ile).
    j.stage("Modlar okunuyor");
    struct Jar { fs::path path; std::string name, sha512; };
    std::vector<Jar> jars;
    std::set<std::string> seen, names;
    std::error_code ec;
    for (const fs::path& dir : {game / "mods", userDir})
        for (fs::directory_iterator it(dir, ec), e; !ec && it != e; it.increment(ec)) {
            const fs::path p = it->path();
            if (!it->is_regular_file(ec) || p.extension() != ".jar") continue;
            std::string s256, s512;
            if (!hash_file_256_512(p, s256, s512) || !seen.insert(s512).second) continue;
            if (!names.insert(U(p.filename())).second) continue;  // aynı ad iki kez: ilk (profil) kalır
            jars.push_back({p, U(p.filename()), s512});
        }

    // Modrinth'te kayıtlı olanlar indirme adresiyle, diğerleri overrides/mods/ içine.
    std::vector<PackFile> remote;
    std::vector<ZipEntry> entries;
    if (!jars.empty() && post) {
        j.stage("Modrinth'te aranıyor");
        std::string body = "{\"hashes\":[", resp;
        for (std::size_t i = 0; i < jars.size(); ++i) body += (i ? ",\"" : "\"") + jars[i].sha512 + "\"";
        body += "],\"algorithm\":\"sha512\"}";
        if (!post("https://api.modrinth.com/v2/version_files", body, resp)) resp.clear(), j.log("Modrinth'e ulaşılamadı: tüm jar'lar pakete gömülüyor");
        for (const auto& jar : jars) {
            PackFile pf;
            if (!resp.empty() && mrpack_parse_known(resp, "mods/" + jar.name, jar.sha512, pf)) remote.push_back(pf);
            else entries.push_back({"overrides/mods/" + jar.name, jar.path, {}});
        }
    } else {
        for (const auto& jar : jars) entries.push_back({"overrides/mods/" + jar.name, jar.path, {}});
    }
    r.remote = int(remote.size()), r.local = int(entries.size());

    // Ayarlar: config/ (özyinelemeli), options.txt, servers.dat, hybridengine/*.properties.
    j.stage("Ayarlar ekleniyor");
    const auto add = [&](const fs::path& p) {
        std::string rel = U(fs::relative(p, game, ec));
        std::replace(rel.begin(), rel.end(), '\\', '/');
        if (ec || rel.empty() || rel.rfind("..", 0) == 0) return;
        if (fs::file_size(p, ec) > 16u * 1024 * 1024 || ec) return;  // dev dosyalar (önbellek, günlük) alınmaz
        entries.push_back({"overrides/" + rel, p, {}});
        ++r.overrides;
    };
    for (fs::recursive_directory_iterator it(game / "config", ec), e; !ec && it != e; it.increment(ec))
        if (it->is_regular_file(ec)) add(it->path());
    ec.clear();
    for (const char* f : {"options.txt", "servers.dat"})
        if (fs::is_regular_file(game / f, ec)) add(game / f);
    for (fs::directory_iterator it(game / "hybridengine", ec), e; !ec && it != e; it.increment(ec))
        if (it->is_regular_file(ec) && it->path().extension() == ".properties") add(it->path());

    char date[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(date, sizeof(date), "%Y%m%d-%H%M", std::localtime(&now));
    entries.insert(entries.begin(), {"modrinth.index.json", {}, mrpack_index_json(name, date, v, remote)});
    const fs::path dir = P(c.mcDir) / "photonpulse" / "exports";
    fs::create_directories(dir, ec);
    r.out = dir / P(mrpack_safe_name(name) + "-" + date + ".mrpack");
    j.stage("Paket yazılıyor");
    return zip_write(r.out, entries, r.err);
}

} // namespace hl

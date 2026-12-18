// modscan.cpp — bkz. modscan.h
#include "modscan.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>

#include "json.h"
#include "net.h"
#include "secure.h"
#include "versions.h"
#include "sha256.h"
#include "sha512.h"
#include "stb_image.h"  // yalnızca zlib çözücü (uygulama skin.cpp'de)
#include "versions.h"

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

// ---- Jar (zip) okuyucu: merkezi dizin + stored/deflate. Zip64 desteklenmez (mod jar'larında yok). ----
constexpr std::uintmax_t kMaxJarBytes = 512ull << 20;
std::uint32_t rd16(const std::string& d, std::size_t o) {
    return static_cast<unsigned char>(d[o]) | static_cast<unsigned char>(d[o + 1]) << 8;
}
std::uint32_t rd32(const std::string& d, std::size_t o) { return rd16(d, o) | rd16(d, o + 2) << 16; }

class Zip {
public:
    bool open(std::string data) {
        d_ = std::move(data);
        if (d_.size() < 22) return false;
        const std::size_t lo = d_.size() > 65557 ? d_.size() - 65557 : 0;
        std::size_t eocd = std::string::npos;
        for (std::size_t i = d_.size() - 22 + 1; i-- > lo;)
            if (rd32(d_, i) == 0x06054b50) {
                eocd = i;
                break;
            }
        if (eocd == std::string::npos) return false;
        const std::uint32_t count = rd16(d_, eocd + 10);
        std::size_t o = rd32(d_, eocd + 16);
        for (std::uint32_t k = 0; k < count; ++k) {
            if (o + 46 > d_.size() || rd32(d_, o) != 0x02014b50) return false;
            const std::size_t n = rd16(d_, o + 28), e = rd16(d_, o + 30), c = rd16(d_, o + 32);
            if (o + 46 + n > d_.size()) return false;
            ents_[d_.substr(o + 46, n)] = {rd16(d_, o + 10), rd32(d_, o + 20), rd32(d_, o + 24), rd32(d_, o + 42)};
            o += 46 + n + e + c;
        }
        return true;
    }
    bool has(const std::string& name) const { return ents_.count(name) != 0; }
    bool read(const std::string& name, std::string& out) const {
        const auto it = ents_.find(name);
        if (it == ents_.end()) return false;
        const Ent& en = it->second;
        if (en.off + 30 > d_.size() || rd32(d_, en.off) != 0x04034b50) return false;
        const std::size_t start = en.off + 30 + rd16(d_, en.off + 26) + rd16(d_, en.off + 28);
        if (start + en.csize > d_.size() || en.usize > (64u << 20)) return false;
        if (en.method == 0) {
            out = d_.substr(start, en.csize);
            return true;
        }
        if (en.method != 8 || en.csize > 0x7fffffffu) return false;
        // v6.2 zip bombası koruması: çıktı, merkezi dizindeki boyutla (en çok 64 MB) sınırlı tampona açılır; akış daha
        // fazlasını üretirse ya da boyut tutmazsa okuma reddedilir (sınırsız malloc yok).
        out.assign(en.usize, '\0');
        const int len = stbi_zlib_decode_noheader_buffer(out.empty() ? nullptr : &out[0], static_cast<int>(en.usize),
                                                         d_.data() + start, static_cast<int>(en.csize));
        if (len < 0 || static_cast<std::uint32_t>(len) != en.usize) return out.clear(), false;
        return true;
    }

private:
    struct Ent {
        std::uint32_t method, csize, usize, off;
    };
    std::string d_;
    std::map<std::string, Ent> ents_;
};

// ---- Mod bilgisi ----
struct Meta {
    std::string loader, id, name, version;
    std::vector<ModDep> deps;
    std::vector<std::string> provides, jars;
};

std::vector<std::string> str_list(const Json& v) {
    std::vector<std::string> out;
    if (v.type == Json::Str) out.push_back(v.s);
    for (const Json& x : v.a)
        if (x.type == Json::Str) out.push_back(x.s);
    return out;
}

std::string strip_group(const std::string& id) {  // Quilt: "grup:id" -> "id"
    const std::size_t c = id.rfind(':');
    return c == std::string::npos ? id : id.substr(c + 1);
}

bool parse_fabric(const Json& j, Meta& m) {
    m.loader = "fabric";
    m.id = j["id"].str();
    m.version = j["version"].str();
    m.name = j["name"].str(m.id);
    for (const auto& [k, v] : j["depends"].o) m.deps.push_back({k, str_list(v)});
    m.provides = str_list(j["provides"]);
    for (const Json& f : j["jars"].a) m.jars.push_back(f["file"].str());
    return !m.id.empty();
}

bool parse_quilt(const Json& j, Meta& m) {
    const Json& q = j["quilt_loader"];
    m.loader = "quilt";
    m.id = q["id"].str();
    m.version = q["version"].str();
    m.name = q["metadata"]["name"].str(m.id);
    for (const Json& d : q["depends"].a) {
        if (d.type == Json::Str) {
            m.deps.push_back({strip_group(d.s), {}});
        } else if (d.type == Json::Obj && !(d["optional"].type == Json::Bool && d["optional"].b)) {
            const Json& v = d["versions"];
            m.deps.push_back({strip_group(d["id"].str()), v.type == Json::Obj ? str_list(v["any"]) : str_list(v)});
        }
    }
    for (const Json& p : q["provides"].a) m.provides.push_back(strip_group(p.type == Json::Str ? p.s : p["id"].str()));
    for (const Json& f : q["jars"].a) m.jars.push_back(f.str());
    return !m.id.empty();
}

// Dönüş: "" = okundu, aksi halde nedeni.
std::string read_meta(const Zip& z, Meta& m) {
    std::string text, perr;
    Json j;
    if (z.has("fabric.mod.json")) {  // ikisi birden varsa Fabric: Quilt da Fabric modlarını yükler
        if (!z.read("fabric.mod.json", text) || !json_parse(text, j, &perr) || !parse_fabric(j, m))
            return "fabric.mod.json okunamadı" + (perr.empty() ? "" : " (" + perr + ")");
        return "";
    }
    if (z.has("quilt.mod.json")) {
        if (!z.read("quilt.mod.json", text) || !json_parse(text, j, &perr) || !parse_quilt(j, m))
            return "quilt.mod.json okunamadı" + (perr.empty() ? "" : " (" + perr + ")");
        return "";
    }
    if (z.has("META-INF/neoforge.mods.toml")) return m.loader = "neoforge", "NeoForge modu; yalnızca Fabric ve Quilt destekleniyor";
    if (z.has("META-INF/mods.toml")) return m.loader = "forge", "Forge modu; yalnızca Fabric ve Quilt destekleniyor";
    return m.loader = "?", "Fabric/Quilt modu değil (fabric.mod.json yok)";
}

// Gömülü jar'ların id'leri (fabric-api alt modülleri gibi), en çok 2 seviye.
void nested_ids(const Zip& z, const std::vector<std::string>& jars, std::vector<std::string>& out, int depth) {
    if (depth > 2) return;
    for (std::size_t i = 0; i < jars.size() && i < 256; ++i) {  // v6.2: gömülü jar sayısı sınırlı
        const std::string& name = jars[i];
        std::string data;
        Zip n;
        Meta m;
        if (!z.read(name, data) || !n.open(std::move(data)) || !read_meta(n, m).empty()) continue;
        out.push_back(m.id);
        out.insert(out.end(), m.provides.begin(), m.provides.end());
        nested_ids(n, m.jars, out, depth + 1);
    }
}

ModInfo scan_jar(const fs::path& p) {
    ModInfo info;
    info.file = U(p.filename());
    std::string data;
    Zip z;
    Meta m;
    std::error_code sec;
    const auto fsz = fs::file_size(p, sec);
    if (!sec && fsz > kMaxJarBytes) info.scanErr = "jar 512 MB sınırını aşıyor";
    else if (!read_text(p, data)) info.scanErr = "dosya okunamadı";
    else if (!z.open(std::move(data))) info.scanErr = "jar (zip) okunamadı";
    else info.scanErr = read_meta(z, m);
    info.id = m.id, info.name = m.name.empty() ? info.file : m.name, info.version = m.version;
    info.loader = m.loader.empty() ? "?" : m.loader;
    info.deps = std::move(m.deps);
    if (info.scanErr.empty()) {
        info.provides.push_back(m.id);
        info.provides.insert(info.provides.end(), m.provides.begin(), m.provides.end());
        nested_ids(z, m.jars, info.provides, 1);
    }
    info.problem = info.scanErr;
    return info;
}

// ---- Sürüm koşulları ----
std::string core(std::string v) {  // "1.21.5-beta.1" / "1.21+build" -> "1.21.5" / "1.21"
    const std::size_t c = v.find_first_of("-+");
    if (c != std::string::npos) v.resize(c);
    return v;
}

std::vector<std::string> parts(const std::string& v) {
    std::vector<std::string> out(1);
    for (char c : v) {
        if (c == '.') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

long num(const std::string& s) { return std::strtol(s.c_str(), nullptr, 10); }

bool wild(const std::string& c) { return c == "x" || c == "X" || c == "*"; }

bool one(std::string tok, const std::string& version) {
    if (tok.empty() || tok == "*") return true;
    std::string op;
    for (const char* o : {">=", "<=", ">", "<", "=", "~", "^"})
        if (tok.rfind(o, 0) == 0) {
            op = o;
            break;
        }
    tok = core(tok.substr(op.size()));
    if (tok.empty()) return true;
    const std::string v = core(version);
    const auto tp = parts(tok), vp = parts(v);
    if (std::any_of(tp.begin(), tp.end(), wild)) {  // "1.21.x": joker öncesi parçalar eşit olmalı
        for (std::size_t i = 0; i < tp.size() && !wild(tp[i]); ++i)
            if (num(i < vp.size() ? vp[i] : "0") != num(tp[i])) return false;
        return true;
    }
    const int c = version_cmp(v, tok);
    if (op == ">=") return c >= 0;
    if (op == "<=") return c <= 0;
    if (op == ">") return c > 0;
    if (op == "<") return c < 0;
    if (op == "~" || op == "^") {  // ~1.21.3 -> <1.22 ; ^1.21 -> <2 ; ~1 -> <2
        if (c < 0) return false;
        const std::size_t k = op == "^" || tp.size() < 2 ? 0 : 1;
        for (std::size_t i = 0; i < k; ++i)
            if (num(i < vp.size() ? vp[i] : "0") != num(tp[i])) return false;
        return num(k < vp.size() ? vp[k] : "0") == num(tp[k]);
    }
    return c == 0;
}

bool fits_mc(const ModInfo& m, const std::string& mc) {
    for (const auto& d : m.deps)
        if (d.id == "minecraft") {
            if (d.ranges.empty()) return true;
            for (const auto& r : d.ranges)
                if (version_matches(r, mc)) return true;
            return false;
        }
    return true;
}

std::string mc_ranges(const ModInfo& m) {
    for (const auto& d : m.deps)
        if (d.id == "minecraft") {
            std::string s;
            for (const auto& r : d.ranges) s += (s.empty() ? "" : " | ") + r;
            return s;
        }
    return "";
}

// Yükleyicinin kendisinin sağladığı id'ler.
const std::set<std::string> kBuiltin = {"minecraft", "java",       "fabricloader", "fabric-loader",
                                        "quilt_loader", "mixinextras"};

// Mod id'si -> Modrinth projesi (çoğunlukla aynıdır).
std::string modrinth_slug(const std::string& id) {
    static const std::map<std::string, std::string> alias = {
        {"fabric", "fabric-api"}, {"architectury", "architectury-api"}, {"cloth-config2", "cloth-config"},
        {"quilted_fabric_api", "qsl"}, {"forgeconfigapiport", "forge-config-api-port"}};
    const auto it = alias.find(id);
    return it == alias.end() ? id : it->second;
}


bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec, ec2;
    if (!fs::is_regular_file(b, ec) || fs::file_size(a, ec) != fs::file_size(b, ec2) || ec || ec2) return false;
    return sha1_file(a) == sha1_file(b);
}

std::vector<std::string> read_lines(const fs::path& p) {
    std::string text;
    std::vector<std::string> out;
    if (!read_text(p, text)) return out;
    std::size_t s = 0;
    for (std::size_t e; (e = text.find('\n', s)) != std::string::npos || s < text.size(); s = e + 1) {
        if (e == std::string::npos) e = text.size();
        std::string l = text.substr(s, e - s);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (!l.empty()) out.push_back(l);
    }
    return out;
}

} // namespace

bool download_dep(const std::string& id, const ModPlan& plan, const fs::path& userDir, Job& job, std::string& err) {
    const std::string loaders = modrinth_loaders(plan.loader, plan.mc);
    const std::string url = "https://api.modrinth.com/v2/project/" + url_encode(modrinth_slug(id)) +
                            "/version?loaders=" + url_encode(loaders) + "&game_versions=" +
                            url_encode("[\"" + plan.mc + "\"]");
    const HttpResult r = http_get(url);
    if (r.status == 404) return err = "Modrinth'te bulunamadı", false;
    if (!r.ok()) return err = r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err, false;
    Json j;
    if (!json_parse(r.body, j, &err)) return err = "Modrinth yanıtı okunamadı: " + err, false;
    if (j.a.empty()) return err = plan.mc + " için uyumlu sürüm yok", false;
    const Json* ver = &j.a[0];  // en yeniden eskiye; kararlı sürüm varsa o
    for (const Json& v : j.a)
        if (v["version_type"].str() == "release") {
            ver = &v;
            break;
        }
    const Json* file = &(*ver)["files"][std::size_t{0}];
    for (const Json& f : (*ver)["files"].a)
        if (f["primary"].type == Json::Bool && f["primary"].b) file = &f;
    const std::string name = (*file)["filename"].str(), dl = (*file)["url"].str(), sha1 = lower((*file)["hashes"]["sha1"].str());
    const std::string sha512 = lower((*file)["hashes"]["sha512"].str());
    if (!safe_name(name) || name.find("..") != std::string::npos || lower(name).size() < 5 ||
        lower(name).compare(name.size() - 4, 4, ".jar") != 0)
        return err = "geçersiz dosya adı: " + name, false;
    if (dl.rfind("https://cdn.modrinth.com/", 0) != 0) return err = "beklenmeyen indirme adresi: " + dl, false;
    if (sha1.size() != 40 || sha512.size() != 128) return err = "SHA-1/SHA-512 yok", false;
    const fs::path dst = userDir / P(name);
    if (!path_within(userDir, dst)) return err = "geçersiz hedef: " + name, false;
    if (sha1_file(dst) == sha1) return true;
    NetPolicy pol;
    pol.pinHost = "modrinth.com";
    pol.maxBytes = 512u << 20;
    if (!http_download(dl, dst, sha1, err, &job.cancel, &pol)) return false;
    std::string h256, h512;
    if (!hash_file_256_512(dst, h256, h512) || h512 != sha512) {  // v6.2: SHA-1 tek başına yetmez, SHA-512 de tutmalı
        std::error_code ec;
        fs::remove(dst, ec);
        return err = "SHA-512 uyuşmuyor, dosya silindi: " + name, false;
    }
    job.log("Bağımlılık indirildi: " + name + " (" + id + ", Modrinth)");
    return true;
}

fs::path user_mods_dir(const fs::path& mcDir) {
    const fs::path d = mcDir / "photonpulse" / "mods";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

bool version_matches(const std::string& range, const std::string& version) {
    // "||" ile ayrılmış seçeneklerden biri; her seçenekte boşlukla ayrılmış parçalar VE ile bağlanır.
    std::size_t s = 0;
    for (;;) {
        const std::size_t e = range.find("||", s);
        const std::string alt = range.substr(s, e == std::string::npos ? std::string::npos : e - s);
        bool all = true;
        std::string tok, pend;
        for (std::size_t i = 0; i <= alt.size(); ++i) {
            const char c = i < alt.size() ? alt[i] : ' ';
            if (!std::isspace(static_cast<unsigned char>(c))) {
                tok += c;
                continue;
            }
            if (tok.empty()) continue;
            if (tok.find_first_of("0123456789xX*") == std::string::npos) {  // yalnızca işleç (">= 1.21"): sonrakine ekle
                pend += tok, tok.clear();
                continue;
            }
            all = all && one(pend + tok, version);
            tok.clear(), pend.clear();
        }
        if (all) return true;
        if (e == std::string::npos) return false;
        s = e + 2;
    }
}

std::vector<ModInfo> scan_mods(const fs::path& dir) {
    std::vector<fs::path> jars;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(dir, ec))
        if (d.is_regular_file(ec) && lower(U(d.path().extension())) == ".jar") jars.push_back(d.path());
    std::sort(jars.begin(), jars.end());
    std::vector<ModInfo> out;
    for (const auto& p : jars) out.push_back(scan_jar(p));
    return out;
}

std::vector<std::string> profile_mod_ids(const fs::path& profileMods) {
    std::vector<std::string> ids;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(profileMods, ec)) {
        const std::string n = lower(U(d.path().filename()));
        if (!d.is_regular_file(ec) || n.rfind(kUserPrefix, 0) == 0 || lower(U(d.path().extension())) != ".jar") continue;
        const ModInfo m = scan_jar(d.path());
        if (m.scanErr.empty()) ids.insert(ids.end(), m.provides.begin(), m.provides.end());
    }
    return ids;
}

std::vector<std::string> evaluate_mods(ModPlan& plan) {
    const std::set<std::string> profile(plan.profileIds.begin(), plan.profileIds.end());
    for (auto& m : plan.mods) {
        m.problem = m.scanErr;
        if (!m.problem.empty()) continue;
        if (m.loader == "quilt" && plan.loader != "quilt") m.problem = "Quilt modu; Fabric ile çalışmaz";
        else if (!fits_mc(m, plan.mc)) m.problem = "Minecraft " + mc_ranges(m) + " gerekiyor (seçili " + plan.mc + ")";
        else if (profile.count(m.id)) m.problem = "profilde zaten var, kopyalanmaz";
    }
    // Aynı id'li birden çok jar: en yeni sürüm kalır.
    for (auto& a : plan.mods) {
        if (!a.problem.empty()) continue;
        for (auto& b : plan.mods)
            if (&a != &b && b.problem.empty() && a.id == b.id &&
                (version_cmp(core(b.version), core(a.version)) > 0 ||
                 (version_cmp(core(b.version), core(a.version)) == 0 && b.file > a.file))) {
                a.problem = "aynı modun başka sürümü kullanılıyor (" + b.file + ")";
                break;
            }
    }
    // Bağımlılıklar: bir mod devre dışı kalınca ona bağlı olanlar da kalır (sabit noktaya kadar).
    std::set<std::string> missing;
    for (bool changed = true; changed;) {
        changed = false;
        std::set<std::string> have(kBuiltin.begin(), kBuiltin.end());
        have.insert(profile.begin(), profile.end());
        for (const auto& m : plan.mods)
            if (m.problem.empty()) have.insert(m.provides.begin(), m.provides.end());
        for (auto& m : plan.mods) {
            if (!m.problem.empty()) continue;
            for (const auto& d : m.deps)
                if (!have.count(d.id)) {
                    m.problem = "eksik bağımlılık: " + d.id;
                    missing.insert(d.id);
                    changed = true;
                    break;
                }
        }
    }
    // Yalnızca hâlâ kimsenin sağlamadığı id'ler indirilir.
    std::set<std::string> have(kBuiltin.begin(), kBuiltin.end());
    have.insert(profile.begin(), profile.end());
    for (const auto& m : plan.mods)
        if (m.problem.empty() || m.problem.rfind("eksik bağımlılık", 0) == 0) have.insert(m.provides.begin(), m.provides.end());
    std::vector<std::string> out;
    for (const auto& id : missing)
        if (!have.count(id)) out.push_back(id);
    // v7.2: HybridEngine'in olay API'si (fabric.mod.json'da "recommends": yoksa mod yine açılır, yalnızca HUD/tick
    // kapalı kalır). Yüklü değilse indirilmek üzere istenir; indirilemezse HybridEngine devre dışı bırakılmaz.
    const std::string api = engine_event_api(plan.loader, plan.mc);
    const bool he = std::any_of(plan.mods.begin(), plan.mods.end(),
                                [](const ModInfo& m) { return m.problem.empty() && m.id == "hybridengine"; });
    if (he && !api.empty() && !have.count(api) && std::find(out.begin(), out.end(), api) == out.end()) out.push_back(api);
    return out;
}

std::string engine_event_api(const std::string& loader, const std::string& mc) {
    if (normalize_loader(loader) == "vanilla" || mc.empty()) return {};
    if (version_cmp(mc, kMinFabricMc) >= 0) return "fabric-api";
    // Legacy Fabric API'nin HUD olayı (rendering-api-v1) 1.6.4 - 1.12.2 arasında var.
    if (legacy_fabric_version(mc) && version_cmp(mc, "1.6.4") >= 0 && version_cmp(mc, "1.12.2") <= 0) return "legacy-fabric-api";
    return {};
}

ModPlan plan_mods(std::vector<ModInfo> mods, const std::vector<std::string>& candidates, const std::string& preferMc,
                  const std::string& preferLoader, bool autoVersion) {
    ModPlan p;
    p.mods = std::move(mods);
    p.mc = preferMc.empty() ? kHomeMc : preferMc;
    p.loader = preferMc.empty() ? "fabric" : preferLoader;  // kurulum profili Fabric
    std::set<std::string> ids;
    bool quiltOnly = false;
    for (const auto& m : p.mods)
        if (m.scanErr.empty()) ids.insert(m.id), quiltOnly = quiltOnly || m.loader == "quilt";
    if (autoVersion && !ids.empty()) {
        if (quiltOnly) p.loader = "quilt";
        auto fitting = [&](const std::string& c) {
            std::size_t n = 0;
            for (const auto& id : ids)
                for (const auto& m : p.mods)
                    if (m.scanErr.empty() && m.id == id && fits_mc(m, c)) {
                        ++n;
                        break;
                    }
            return n;
        };
        // Seçili sürüm hepsine uyuyorsa değişmez (HybridEngine kurulum profili gereksiz yere bırakılmasın).
        std::string best;
        std::size_t bestN = 0;
        const bool keep = !(p.loader == "quilt" && p.mc == kHomeMc) && fitting(p.mc) == ids.size();
        for (const auto& c : candidates) {
            if (keep) break;
            if (p.loader == "quilt" && c == kHomeMc) continue;  // kurulum profili Quilt değil
            const std::size_t n = fitting(c);
            if (best.empty() || n > bestN) best = c, bestN = n;
            if (n == ids.size()) break;
        }
        if (!best.empty() && best != p.mc) {
            p.mc = best;
            p.notes.push_back("Sürüm modlara göre seçildi: " + best + " " + p.loader + " (" + std::to_string(bestN) + "/" +
                              std::to_string(ids.size()) + " mod uyumlu)");
        }
    }
    if (p.mc == kHomeMc && p.loader == "quilt") p.loader = "fabric";
    evaluate_mods(p);
    return p;
}

bool resolve_deps(const fs::path& userDir, ModPlan& plan, Job& job, std::string& err) {
    std::set<std::string> tried;
    for (int round = 0; round < 3; ++round) {
        std::vector<std::string> todo;
        for (const auto& id : evaluate_mods(plan))
            if (tried.insert(id).second) todo.push_back(id);
        if (todo.empty()) break;
        bool any = false;
        for (const auto& id : todo) {
            if (job.cancel) return err = "iptal edildi", false;
            job.stage("Bağımlılık aranıyor: " + id);
            std::string e;
            if (download_dep(id, plan, userDir, job, e)) any = true;
            else plan.notes.push_back("Bağımlılık indirilemedi: " + id + " (" + e + ")");
        }
        if (!any) break;
        plan.mods = scan_mods(userDir);
    }
    evaluate_mods(plan);
    return true;
}

bool sync_mods(const fs::path& userDir, const fs::path& profileMods, ModPlan& plan, std::string& err) {
    std::error_code ec;
    const fs::path list = profileMods / kSyncedList;
    const std::vector<std::string> old = read_lines(list);
    std::vector<std::string> want;
    for (const auto& m : plan.mods)
        if (m.problem.empty()) want.push_back(kUserPrefix + m.file);
    if (old.empty() && want.empty()) return true;
    fs::create_directories(profileMods, ec);
    // Önce birleşik liste: yarıda kalırsa kopyalanmış jar'lar kilitler tarafından fazla sayılmasın.
    std::set<std::string> all(old.begin(), old.end());
    all.insert(want.begin(), want.end());
    auto write_list = [&](const std::set<std::string>& s) {
        std::string text;
        for (const auto& n : s) text += n + "\n";
        return write_text(list, text);
    };
    if (!write_list(all)) return err = "yazılamadı: " + U(list), false;
    int copied = 0, removed = 0;
    for (const auto& m : plan.mods) {
        if (!m.problem.empty()) continue;
        const fs::path src = userDir / P(m.file), dst = profileMods / P(kUserPrefix + m.file);
        if (same_file(src, dst)) continue;
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
        if (ec) return err = "kopyalanamadı (oyun açık mı?): " + m.file + " — " + ec.message(), false;
        ++copied;
    }
    const std::set<std::string> keep(want.begin(), want.end());
    for (const auto& n : old) {
        if (keep.count(n) || lower(n).rfind(kUserPrefix, 0) != 0 || n.find_first_of("/\\") != std::string::npos) continue;
        fs::remove(profileMods / P(n), ec);
        if (ec) return err = "silinemedi (oyun açık mı?): " + n + " — " + ec.message(), false;
        ++removed;
    }
    if (keep.empty()) fs::remove(list, ec);
    else if (!write_list(keep)) return err = "yazılamadı: " + U(list), false;
    plan.notes.push_back("Profil modları eşitlendi: " + std::to_string(keep.size()) + " kullanıcı modu (" +
                         std::to_string(copied) + " kopyalandı, " + std::to_string(removed) + " kaldırıldı)");
    return true;
}

bool reveal_file(const fs::path& file) {
#ifdef _WIN32
    const std::wstring args = L"/select,\"" + file.wstring() + L"\"";
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
#else
    return open_folder(file.parent_path());
#endif
}

bool open_folder(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
#ifdef _WIN32
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    const std::string x = opener_command();  // v7.0: macOS /usr/bin/open
    std::string err;
    return !x.empty() && spawn_detached({x, U(dir)}, dir, data_file("xdg-open.log"), err) > 0;
#endif
}

} // namespace hl

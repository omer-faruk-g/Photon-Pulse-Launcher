// catalog.cpp — v4.1 Katalog Pazarı: index/manifest ayrıştırma, biçim denetimi, indirme yedeği, filtre ve gönderim kodu
// (bkz. catalog.h). Kurulum catalog_install.cpp'de, paketleme catalog_pack.cpp'de.
#include "catalog.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>

#include "i18n.h"
#include "json.h"
#include "launch.h"
#include "secure.h"
#include "sha256.h"

namespace hl {

const char* const kCatalogTags[5] = {"pvp", "survival", "smp", "lowend", "mobile"};

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool only(const std::string& s, const char* extra) {
    for (unsigned char ch : s)
        if (!std::isalnum(ch) && !std::strchr(extra, ch)) return false;
    return true;
}

bool no_ctrl(const std::string& s) {
    for (unsigned char ch : s)
        if (ch < 0x20 || ch == 0x7f) return false;
    return true;
}

// Tek satır: kontrol karakterleri boşluk olur, baş/son boşluk atılır, en çok max bayt (UTF-8 ortasından kesilmez).
std::string one_line(const std::string& s, std::size_t max) {
    std::string o;
    for (unsigned char ch : s) o.push_back(ch < 0x20 || ch == 0x7f ? ' ' : char(ch));
    while (!o.empty() && o.back() == ' ') o.pop_back();
    o.erase(0, o.find_first_not_of(' ') == std::string::npos ? o.size() : o.find_first_not_of(' '));
    if (o.size() > max) {
        o.resize(max);
        while (!o.empty() && (static_cast<unsigned char>(o.back()) & 0xC0) == 0x80) o.pop_back();
        if (!o.empty() && static_cast<unsigned char>(o.back()) >= 0xC0) o.pop_back();
    }
    return o;
}

std::string pct_decode(const std::string& s, bool& ok) {
    std::string o;
    ok = true;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            o.push_back(s[i]);
            continue;
        }
        if (i + 2 >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i + 1])) ||
            !std::isxdigit(static_cast<unsigned char>(s[i + 2])))
            return ok = false, "";
        o.push_back(static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16)));
        i += 2;
    }
    return o;
}

bool modrinth_id(const std::string& s) { return s.size() == 8 && only(s, ""); }

bool flag(const Json& j, const char* k, bool def) { return j[k].type == Json::Bool ? j[k].b : def; }

std::string q(const std::string& s) { return "\"" + json_escape(s) + "\""; }
const char* b(bool v) { return v ? "true" : "false"; }

std::string num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    return buf;
}

// "1.21.11" > "1.21.8", "26.4" > "1.21.11"; sayısal olmayan parçalar metin olarak.
bool mc_newer(const std::string& a, const std::string& b) {
    std::size_t i = 0, k = 0;
    while (i < a.size() || k < b.size()) {
        const std::size_t ei = std::min(a.find('.', i), a.size()), ek = std::min(b.find('.', k), b.size());
        const std::string pa = a.substr(i, ei - i), pb = b.substr(k, ek - k);
        const bool na = !pa.empty() && pa.find_first_not_of("0123456789") == std::string::npos;
        const bool nb = !pb.empty() && pb.find_first_not_of("0123456789") == std::string::npos;
        if (na && nb && std::stol(pa) != std::stol(pb)) return std::stol(pa) > std::stol(pb);
        if (!(na && nb) && pa != pb) return pa > pb;
        i = ei + 1, k = ek + 1;
    }
    return false;
}

HttpResult do_get(const CatalogNet& n, const std::string& url) {
    return n.get ? n.get(url) : http_get(url);
}

std::string sha256_str(const std::string& s) {
    Sha256 h;
    h.update(s.data(), s.size());
    return h.hex();
}

} // namespace

bool catalog_valid_tag(const std::string& tag) {
    return std::find(std::begin(kCatalogTags), std::end(kCatalogTags), tag) != std::end(kCatalogTags);
}

const char* catalog_tag_name(const std::string& tag) {
    if (tag == "pvp") return T("PvP");
    if (tag == "survival") return T("Survival");
    if (tag == "smp") return T("SMP");
    if (tag == "lowend") return T("Düşük Sistem");
    if (tag == "mobile") return T("Mobil");
    return T("Diğer");
}

bool catalog_valid_id(const std::string& id) {
    return id.size() >= 3 && id.size() <= 64 && id.front() != '-' && id.back() != '-' && only(id, "-") && lower(id) == id;
}

bool catalog_valid_file(const std::string& f) {
    return !f.empty() && f.size() <= 128 && only(f, "._+-") && f.find("..") == std::string::npos && f.front() != '.' &&
           lower(f).size() > 4 && lower(f).compare(f.size() - 4, 4, ".jar") == 0 && safe_name(f);  // safe_name: CON.jar vb.
}

bool catalog_valid_mc(const std::string& mc) { return !mc.empty() && mc.size() <= 32 && only(lower(mc), ".-") && lower(mc) == mc; }

bool catalog_valid_name(const std::string& n) {
    return !n.empty() && n.size() <= 40 && no_ctrl(n) && n.front() != ' ' && n.back() != ' ';
}

bool catalog_valid_hex(const std::string& s, std::size_t len) {
    return s.size() == len && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

bool catalog_safe_url(const CatalogMod& m, std::string& err) {
    const std::string base = "https://cdn.modrinth.com/data/";
    const std::string& u = m.url;
    if (u.compare(0, base.size(), base) != 0) return err = "yalnızca https://cdn.modrinth.com kabul edilir: " + m.file, false;
    const std::string rest = u.substr(base.size());  // <proje>/versions/<sürüm>/<dosya>
    const std::string want = m.project + "/versions/" + m.version + "/";
    if (!modrinth_id(m.project) || !modrinth_id(m.version) || rest.compare(0, want.size(), want) != 0)
        return err = "adres proje/sürüm kimliğiyle uyuşmuyor: " + m.file, false;
    const std::string seg = rest.substr(want.size());
    bool ok = false;
    if (seg.empty() || !only(seg, "._+-%") || pct_decode(seg, ok) != m.file || !ok || !catalog_valid_file(m.file))
        return err = "adresteki dosya adı geçersiz: " + m.file, false;
    return true;
}

bool catalog_parse_index(const std::string& body, CatalogIndex& out, std::string& err) {
    if (body.size() > kCatMaxIndex) return err = "katalog listesi çok büyük", false;
    Json j;
    if (!json_parse(body, j, &err)) return err = "katalog listesi okunamadı: " + err, false;
    if (j["format"].str() != "ppl-catalog/1") return err = "bilinmeyen katalog biçimi (launcher'ı güncelle)", false;
    out = {};
    out.updated = one_line(j["updated"].str(), 32);
    std::set<std::string> ids;
    for (const Json& e : j["packs"].a) {
        CatalogEntry c;
        c.id = e["id"].str();
        c.name = one_line(e["name"].str(), 40);
        c.author = one_line(e["author"].str(), 39);
        c.tag = e["tag"].str();
        c.mc = e["mc"].str();
        c.loader = e["loader"].str("fabric");
        c.mods = static_cast<int>(e["mods"].num(0));
        c.manifest = e["manifest"].str();
        c.sha256 = lower(e["sha256"].str());
        c.bytes = static_cast<long long>(e["bytes"].num(0));
        c.updated = one_line(e["updated"].str(), 32);
        c.broken = e["status"].str("ok") != "ok";
        c.bench.avgFps = e["bench"]["avgFps"].num(0), c.bench.low1Fps = e["bench"]["low1Fps"].num(0);
        c.bench.gpu = one_line(e["bench"]["gpu"].str(), 48);
        for (const Json& f : e["fps"].a) {  // v7.7: en çok 40 satır; anahtarı launcher kendisi yeniden üretir
            if (c.fps.size() >= 40) break;
            CatalogFps r;
            r.gpu = one_line(f["gpu"].str(), 48), r.key = catalog_gpu_key(r.gpu);
            r.avg = f["avg"].num(0), r.low1 = f["low1"].num(0), r.n = static_cast<int>(f["n"].num(0));
            if (r.key.size() >= 3 && r.avg > 0 && r.avg <= 5000 && r.low1 >= 0 && r.n > 0) c.fps.push_back(std::move(r));
        }
        // Bozuk ya da tanımsız kayıt atlanır, liste yine gösterilir.
        if (!catalog_valid_id(c.id) || !catalog_valid_name(c.name) || !catalog_valid_tag(c.tag) || !catalog_valid_mc(c.mc) ||
            c.manifest != "packs/" + c.id + ".pplpack.json" || !catalog_valid_hex(c.sha256, 64) || c.bytes <= 0 ||
            c.bytes > static_cast<long long>(kCatMaxManifest) || c.mods < 1 || c.mods > kCatMaxMods || !ids.insert(c.id).second)
            continue;
        out.packs.push_back(std::move(c));
    }
    return true;
}

bool catalog_parse_pack(const std::string& body, CatalogPack& p, std::string& err) {
    if (body.size() > kCatMaxManifest) return err = "manifest 96 KB sınırını aşıyor", false;
    Json j;
    if (!json_parse(body, j, &err)) return err = "manifest okunamadı: " + err, false;
    if (j["format"].str() != "ppl-pack/1") return err = "bilinmeyen manifest biçimi", false;
    p = {};
    p.id = j["id"].str(), p.name = j["name"].str(), p.author = j["author"].str();
    p.description = one_line(j["description"].str(), 300);
    p.tag = j["tag"].str(), p.mc = j["mc"].str(), p.loader = j["loader"].str("fabric"), p.loaderVersion = j["loaderVersion"].str();
    if (!catalog_valid_id(p.id)) return err = "geçersiz paket kimliği", false;
    if (!catalog_valid_name(p.name)) return err = "geçersiz paket adı", false;
    if (!p.author.empty() && (p.author.size() > 39 || !only(p.author, "-"))) return err = "geçersiz yapımcı adı", false;
    if (!catalog_valid_tag(p.tag)) return err = "bilinmeyen etiket: " + p.tag, false;
    if (!catalog_valid_mc(p.mc)) return err = "geçersiz Minecraft sürümü", false;
    if (p.loader != "fabric" && p.loader != "quilt") return err = "desteklenmeyen yükleyici: " + p.loader, false;
    if (!p.loaderVersion.empty() && !catalog_valid_mc(p.loaderVersion)) return err = "geçersiz yükleyici sürümü", false;
    const Json& s = j["settings"];
    p.xmxMb = static_cast<int>(s["xmxMb"].num(4096));
    if (p.xmxMb < 1024 || p.xmxMb > 16384) return err = "RAM 1024-16384 MB olmalı", false;
    const Json& h = s["hud"];
    p.hudFps = flag(h, "fps", true), p.hudCps = flag(h, "cps", false), p.hudPing = flag(h, "ping", false);
    p.hudZoom = flag(h, "zoom", false);
    p.zoomKey = h["zoomKey"].str("C");
    p.zoomFactor = static_cast<float>(h["zoomFactor"].num(4));
    if (!valid_zoom_key(p.zoomKey)) return err = "geçersiz zoom tuşu", false;
    if (!(p.zoomFactor >= 1.5f && p.zoomFactor <= 50.f)) return err = "zoom 1.5-50 olmalı", false;
    if (s["quick"].a.size() > static_cast<std::size_t>(kMaxQuick)) return err = "en çok 9 kısa komut", false;
    for (const Json& x : s["quick"].a) {
        QuickCmd c{x["key"].str(), x["cmd"].str()};
        if (!valid_quick_cmd(c.cmd) || (!c.key.empty() && !valid_zoom_key(c.key))) return err = "geçersiz kısa komut", false;
        std::string why;
        if (!pack_quick_cmd_safe(c.cmd, &why)) return err = "güvensiz kısa komut: " + why, false;
        p.quick.push_back(c);
    }
    p.bench.avgFps = j["bench"]["avgFps"].num(0), p.bench.low1Fps = j["bench"]["low1Fps"].num(0);
    p.bench.gpu = one_line(j["bench"]["gpu"].str(), 48);
    const auto& mods = j["mods"].a;
    if (mods.empty() || mods.size() > static_cast<std::size_t>(kCatMaxMods)) return err = "mod sayısı 1-150 olmalı", false;
    std::set<std::string> files, hashes;
    for (const Json& m : mods) {
        CatalogMod c;
        c.name = one_line(m["name"].str(), 64), c.project = m["project"].str(), c.version = m["version"].str();
        c.file = m["file"].str(), c.url = m["url"].str(), c.size = static_cast<long long>(m["size"].num(0));
        c.sha1 = lower(m["sha1"].str()), c.sha512 = lower(m["sha512"].str()), c.sha256 = lower(m["sha256"].str());
        if (!catalog_safe_url(c, err)) return false;
        if (c.size <= 0 || c.size > 256LL * 1024 * 1024) return err = "geçersiz dosya boyutu: " + c.file, false;
        if (!catalog_valid_hex(c.sha1, 40) || !catalog_valid_hex(c.sha512, 128) || !catalog_valid_hex(c.sha256, 64))
            return err = "eksik ya da geçersiz özet: " + c.file, false;
        if (!files.insert(lower(c.file)).second || !hashes.insert(c.sha512).second) return err = "aynı mod iki kez: " + c.file, false;
        if (lower(c.file).rfind("hybridengine", 0) == 0) return err = "HybridEngine jar'ı manifeste konmaz", false;
        p.mods.push_back(std::move(c));
    }
    return true;
}

std::string catalog_pack_json(const CatalogPack& p) {
    std::string s = "{\n  \"format\": \"ppl-pack/1\",\n  \"id\": " + q(p.id) + ",\n  \"name\": " + q(p.name) + ",\n  \"author\": " +
                    q(p.author) + ",\n  \"description\": " + q(p.description) + ",\n  \"tag\": " + q(p.tag) + ",\n  \"mc\": " +
                    q(p.mc) + ",\n  \"loader\": " + q(p.loader) + ",\n  \"loaderVersion\": " + q(p.loaderVersion) + ",\n";
    char zf[32];
    std::snprintf(zf, sizeof(zf), "%.2f", p.zoomFactor);
    s += "  \"settings\": {\"xmxMb\": " + std::to_string(p.xmxMb) + ", \"hud\": {\"fps\": " + b(p.hudFps) + ", \"cps\": " +
         b(p.hudCps) + ", \"ping\": " + b(p.hudPing) + ", \"zoom\": " + b(p.hudZoom) + ", \"zoomKey\": " + q(p.zoomKey) +
         ", \"zoomFactor\": " + zf + "}, \"quick\": [";
    for (std::size_t i = 0; i < p.quick.size(); ++i)
        s += std::string(i ? ", " : "") + "{\"key\": " + q(p.quick[i].key) + ", \"cmd\": " + q(p.quick[i].cmd) + "}";
    s += "]},\n";
    if (p.bench.any())
        s += "  \"bench\": {\"avgFps\": " + num(p.bench.avgFps) + ", \"low1Fps\": " + num(p.bench.low1Fps) + ", \"gpu\": " +
             q(p.bench.gpu) + "},\n";
    s += "  \"mods\": [";
    for (std::size_t i = 0; i < p.mods.size(); ++i) {
        const CatalogMod& m = p.mods[i];
        s += std::string(i ? "," : "") + "\n    {\"name\": " + q(m.name) + ", \"project\": " + q(m.project) + ", \"version\": " +
             q(m.version) + ", \"file\": " + q(m.file) + ", \"url\": " + q(m.url) + ", \"size\": " + std::to_string(m.size) +
             ", \"sha1\": " + q(m.sha1) + ", \"sha512\": " + q(m.sha512) + ", \"sha256\": " + q(m.sha256) + "}";
    }
    return s + (p.mods.empty() ? "]\n}\n" : "\n  ]\n}\n");
}

std::string catalog_raw_url(const std::string& path) {
    return "https://raw.githubusercontent.com/" + std::string(kCatalogRepo) + "/main/" + path;
}
std::string catalog_cdn_url(const std::string& path) {
    return "https://cdn.jsdelivr.net/gh/" + std::string(kCatalogRepo) + "@main/" + path;
}

bool catalog_fetch_index(const CatalogNet& net, const fs::path& cacheFile, CatalogIndex& out, bool& fromCache, std::string& err) {
    fromCache = false;
    std::string netErr;
    for (const std::string& url : {catalog_raw_url("catalog-index.json"), catalog_cdn_url("catalog-index.json")}) {
        const HttpResult r = do_get(net, url);
        if (!r.ok()) {
            netErr = r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err;
            continue;
        }
        if (!catalog_parse_index(r.body, out, err)) return false;  // biçim hatası: yedek de aynı dosyayı verir
        std::error_code ec;
        fs::create_directories(cacheFile.parent_path(), ec);
        write_text(cacheFile, r.body);
        return true;
    }
    std::string cached;
    if (read_text(cacheFile, cached) && catalog_parse_index(cached, out, err)) return fromCache = true, true;
    return err = "katalog alınamadı (" + netErr + ")", false;
}

bool catalog_fetch_pack(const CatalogNet& net, const CatalogEntry& e, CatalogPack& out, std::string& raw, std::string& err) {
    if (e.manifest != "packs/" + e.id + ".pplpack.json") return err = "geçersiz manifest yolu", false;
    err = "manifest alınamadı";
    for (const std::string& url : {catalog_raw_url(e.manifest), catalog_cdn_url(e.manifest)}) {
        const HttpResult r = do_get(net, url);
        if (!r.ok()) {
            err = "manifest alınamadı (" + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err) + ")";
            continue;
        }
        // jsDelivr eski bir kopya verebilir: özet index'le tutmuyorsa sonraki kaynak denenir.
        if (r.body.size() > kCatMaxManifest || sha256_str(r.body) != e.sha256) {
            err = "manifestin SHA-256'sı katalog listesiyle uyuşmuyor";
            continue;
        }
        if (!catalog_parse_pack(r.body, out, err)) return false;
        if (out.id != e.id) return err = "manifest kimliği listeyle uyuşmuyor", false;
        raw = r.body;
        return true;
    }
    return false;
}

std::vector<std::size_t> catalog_filter(const CatalogIndex& idx, const CatalogFilter& f) {
    std::vector<std::size_t> out;
    const std::string qq = lower(f.query);
    for (std::size_t i = 0; i < idx.packs.size(); ++i) {
        const CatalogEntry& e = idx.packs[i];
        if (!f.tag.empty() && e.tag != f.tag) continue;
        if (!f.mc.empty() && e.mc != f.mc) continue;
        if (!qq.empty() && lower(e.name + " " + e.author).find(qq) == std::string::npos) continue;
        out.push_back(i);
    }
    std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) {
        const CatalogEntry &x = idx.packs[a], &y = idx.packs[b];
        if (x.broken != y.broken) return !x.broken;  // bozuklar sonda
        if (f.sort == 1) return x.bench.avgFps > y.bench.avgFps;
        if (f.sort == 2) return x.mods < y.mods;
        return x.updated > y.updated;
    });
    return out;
}

std::vector<std::string> catalog_mc_list(const CatalogIndex& idx) {
    std::vector<std::string> v;
    for (const auto& e : idx.packs)
        if (std::find(v.begin(), v.end(), e.mc) == v.end()) v.push_back(e.mc);
    std::sort(v.begin(), v.end(), mc_newer);
    return v;
}

std::string catalog_submit_code(const CatalogPack& p) {
    // Satır tabanlı (";" yok): bot scripts/lib/submit.mjs ile okur.
    std::string s = "PPLPACK1\nname=" + one_line(p.name, 40) + "\ntag=" + p.tag + "\nmc=" + p.mc + "\nloader=" + p.loader;
    if (!p.loaderVersion.empty()) s += "\nloaderVersion=" + p.loaderVersion;
    s += "\nxmx=" + std::to_string(p.xmxMb) + "\nhud=";
    std::string hud;
    for (const auto& [on, key] : {std::pair<bool, const char*>{p.hudFps, "fps"}, {p.hudCps, "cps"}, {p.hudPing, "ping"}, {p.hudZoom, "zoom"}})
        if (on) hud += (hud.empty() ? "" : ",") + std::string(key);
    char zf[32];
    std::snprintf(zf, sizeof(zf), "%.2f", p.zoomFactor);
    s += (hud.empty() ? "-" : hud) + "\nzoom=" + p.zoomKey + " " + zf;
    for (const auto& c : p.quick) s += "\nq=" + (c.key.empty() ? std::string("-") : c.key) + " " + one_line(c.cmd, 101);
    if (!p.description.empty()) s += "\ndesc=" + one_line(p.description, 300);
    if (p.bench.any()) s += "\nbench=" + num(p.bench.avgFps) + " " + num(p.bench.low1Fps) + " " + one_line(p.bench.gpu, 48);
    for (const auto& m : p.mods) s += "\nv=" + m.project + "/" + m.version + "/" + m.sha512.substr(0, 16);
    return s + "\n";
}

std::string catalog_issue_url(const CatalogPack& p, const std::string& code, bool& fits) {
    const std::string base = "https://github.com/" + std::string(kCatalogRepo) + "/issues/new?template=paket.yml&title=" +
                             url_encode("[Paket] " + one_line(p.name, 40));
    const std::string full = base + "&code=" + url_encode(code);
    fits = full.size() <= kCatMaxIssueUrl;
    return fits ? full : base;
}

// ---- v7.7 "Senin GPU'nda kaç FPS?" ----
std::string catalog_gpu_key(const std::string& gpu) {
    std::string s = gpu.substr(0, gpu.find('/'));
    // Parantez içleri atılır ("(R)", "(TM)", "(radeonsi, navi23, ...)"). JS'deki /\([^()]*\)/g ile aynı: içinde başka parantez
    // olmayan her "(...)" bir boşluk olur, eşleşmeyen parantez metinde kalır.
    std::string t;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '(') {
            const std::size_t j = s.find_first_of("()", i + 1);
            if (j != std::string::npos && s[j] == ')') {
                t += ' ', i = j;
                continue;
            }
        }
        t += s[i];
    }
    static const std::set<std::string> drop = {"nvidia", "amd", "ati", "intel", "mesa", "apple", "qualcomm", "arm", "corporation", "inc", "tm", "r", "gpu"};
    std::string out, w;
    auto flush = [&] {
        if (!w.empty() && !drop.count(w)) out += (out.empty() ? "" : " ") + w;
        w.clear();
    };
    for (char c : t) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) && u < 128) w += static_cast<char>(std::tolower(u));
        else flush();
    }
    flush();
    if (out.size() > 40) out.resize(40);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

bool catalog_gpu_software(const std::string& key) {
    for (const char* s : {"llvmpipe", "softpipe", "swiftshader", "software"})
        if (key.find(s) != std::string::npos) return true;
    return false;
}

namespace {
double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    const std::size_t m = v.size() / 2;
    return v.size() % 2 ? v[m] : (v[m - 1] + v[m]) / 2;
}
const CatalogFps* fps_row(const CatalogEntry& e, const std::string& key) {
    for (const auto& r : e.fps)
        if (r.key == key) return &r;
    return nullptr;
}
} // namespace

FpsEstimate catalog_fps_estimate(const CatalogIndex& idx, const CatalogEntry& e, const std::string& myKey, const std::vector<FpsMine>& mine) {
    FpsEstimate out;
    for (const auto& m : mine)
        if (m.packId == e.id && m.avg > 0) {
            out.kind = FpsEstimate::Own, out.avg = m.avg, out.low1 = m.low1, out.n = 1;
            return out;
        }
    if (myKey.size() < 3) return out;
    if (const CatalogFps* r = fps_row(e, myKey)) {
        out.kind = FpsEstimate::Same, out.avg = r->avg, out.low1 = r->low1, out.n = r->n;
        return out;
    }
    // Bu kartın (benim) diğer paketlerdeki FPS'i: önce kendi ölçümüm, yoksa topluluk medyanı.
    auto my_fps = [&](const CatalogEntry& p) -> double {
        for (const auto& m : mine)
            if (m.packId == p.id && m.avg > 0) return m.avg;
        const CatalogFps* r = fps_row(p, myKey);
        return r ? r->avg : 0;
    };
    std::vector<double> avg, low;
    for (const auto& g : e.fps) {
        if (g.key == myKey || catalog_gpu_software(g.key)) continue;
        for (const auto& p : idx.packs) {
            if (p.id == e.id) continue;
            const double mf = my_fps(p);
            const CatalogFps* gr = mf > 0 ? fps_row(p, g.key) : nullptr;
            if (!gr || gr->avg <= 0) continue;
            const double ratio = mf / gr->avg;
            avg.push_back(g.avg * ratio), low.push_back(g.low1 * ratio);
        }
    }
    if (avg.empty()) return out;
    out.kind = FpsEstimate::Scaled, out.avg = median(avg), out.low1 = median(low), out.n = static_cast<int>(avg.size());
    return out;
}

std::string catalog_fps_code(const std::string& packId, const std::string& manifestSha256, const std::string& gpu, const std::string& mc,
                             double avg, double low1, double seconds) {
    char nums[96];
    std::snprintf(nums, sizeof(nums), "avg=%.1f\nlow1=%.1f\nsec=%.0f", avg, std::min(low1, avg), seconds);
    return "PPLFPS1\npack=" + packId + "\nsha=" + lower(manifestSha256).substr(0, 16) + "\ngpu=" + one_line(gpu, 48) + "\nmc=" + mc + "\n" + nums;
}

std::string catalog_fps_issue_url(const std::string& packName, const std::string& code) {
    return "https://github.com/" + std::string(kCatalogRepo) + "/issues/new?template=fps.yml&title=" + url_encode("[FPS] " + one_line(packName, 40)) +
           "&code=" + url_encode(code);
}

} // namespace hl

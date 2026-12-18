// category.cpp — v4.0 kategori modeli (bkz. category.h).
#include "category.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <random>

#include "json.h"
#include "launch.h"
#include "versions.h"
#include "platform.h"

namespace hl {

namespace {

std::string new_id(const Config& c) {
    static std::mt19937 rng{std::random_device{}()};
    static const char* hex = "0123456789abcdef";
    for (;;) {
        std::string id = "c";
        for (int i = 0; i < 8; ++i) id += hex[rng() & 15];
        bool used = false;
        for (const auto& k : c.categories) used |= k.id == id;
        if (!used) return id;
    }
}

bool valid_id(const std::string& id) {
    if (id.empty() || id.size() > 24) return false;
    for (char ch : id)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')) return false;
    return true;
}

Category from_working(const Config& c, Category k) {
    k.selMc = c.selMc, k.selLoader = c.selLoader, k.loaderVer = c.selLoaderVer, k.autoVersion = c.autoVersion, k.xmxMb = c.xmxMb;
    k.hudFps = c.hudFps, k.hudCps = c.hudCps, k.hudPing = c.hudPing, k.hudZoom = c.hudZoom;
    k.zoomKey = c.zoomKey, k.zoomFactor = c.zoomFactor, k.analysis = c.analysis, k.quick = c.quick;
    return k;
}

std::string q(const std::string& s) { return "\"" + json_escape(s) + "\""; }
const char* b(bool v) { return v ? "true" : "false"; }

} // namespace

bool valid_category_name(const std::string& n) {
    if (n.empty() || n.size() > 24 || n.front() == ' ' || n.back() == ' ') return false;
    for (unsigned char ch : n)
        if (ch < 0x20 || ch == 0x7f) return false;
    return true;
}

bool valid_quick_cmd(const std::string& c) {
    if (c.size() < 2 || c.size() > 101 || c[0] != '/' || c[1] == ' ') return false;
    for (unsigned char ch : c)
        if (ch < 0x20 || ch == 0x7f) return false;
    return true;
}

bool valid_server_addr(const std::string& a) {
    if (a.empty() || a.size() > 253) return false;
    std::string host = a, port;
    if (a.front() == '[') {  // [IPv6]:port
        const auto e = a.find(']');
        if (e == std::string::npos) return false;
        host = a.substr(1, e - 1);
        if (e + 1 < a.size()) {
            if (a[e + 1] != ':') return false;
            port = a.substr(e + 2);
        }
    } else if (const auto c = a.rfind(':'); c != std::string::npos) {
        if (a.find(':') != c) return false;  // köşeli parantezsiz IPv6 kabul edilmez
        host = a.substr(0, c), port = a.substr(c + 1);
    }
    if (host.empty()) return false;
    for (unsigned char ch : host)
        if (!(std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_' || ch == ':')) return false;
    if (a.find(':') != std::string::npos && port.empty()) return false;
    if (!port.empty()) {
        if (port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) return false;
        const int p = std::atoi(port.c_str());
        if (p < 1 || p > 65535) return false;
    }
    return true;
}

void categories_read(const Json& j, Config& c) {
    c.categories.clear();
    for (const Json& e : j["categories"].a) {
        if (static_cast<int>(c.categories.size()) >= kMaxCategories) break;
        Category k;
        k.id = e["id"].str();
        k.name = e["name"].str();
        if (!valid_id(k.id) || !valid_category_name(k.name) || category_find(c, k.id)) continue;
        k.legacy = e["legacy"].type == Json::Bool && e["legacy"].b;
        k.selMc = e["selMc"].str();
        k.selLoader = normalize_loader(e["selLoader"].str("fabric"));
        k.loaderVer = e["loaderVer"].str();
        if (k.loaderVer.size() > 64 || k.loaderVer.find_first_of("/\\\" ") != std::string::npos) k.loaderVer.clear();
        k.autoVersion = !(e["autoVersion"].type == Json::Bool && !e["autoVersion"].b);
        k.xmxMb = std::clamp(static_cast<int>(e["xmxMb"].num(4096)), 1024, 65536);
        auto flag = [&](const char* key, bool def) { return e[key].type == Json::Bool ? e[key].b : def; };
        k.hudFps = flag("hudFps", true), k.hudCps = flag("hudCps", false);
        k.hudPing = flag("hudPing", false), k.hudZoom = flag("hudZoom", false);
        k.analysis = flag("analysis", false);
        k.zoomKey = e["zoomKey"].str("C");
        if (!valid_zoom_key(k.zoomKey)) k.zoomKey = "C";
        k.zoomFactor = static_cast<float>(e["zoomFactor"].num(4));
        if (!(k.zoomFactor >= 1.5f && k.zoomFactor <= 50.f)) k.zoomFactor = 4.f;
        for (const Json& qc : e["quick"].a) {
            QuickCmd x{qc["key"].str(), qc["cmd"].str()};
            if (static_cast<int>(k.quick.size()) < kMaxQuick && valid_quick_cmd(x.cmd) && (x.key.empty() || valid_zoom_key(x.key)))
                k.quick.push_back(x);
        }
        k.catalogId = e["catalogId"].str();
        k.catalogSha256 = e["catalogSha256"].str();
        k.catalogPending = flag("catalogPending", false);
        c.categories.push_back(k);
    }
    c.activeCategory = j["activeCategory"].str();
    c.servers.clear();
    for (const Json& e : j["servers"].a) {
        FavServer s{e["name"].str(), e["addr"].str(), e["category"].str()};
        if (s.name.empty()) s.name = s.addr;
        if (static_cast<int>(c.servers.size()) < kMaxServers && valid_server_addr(s.addr) && valid_category_name(s.name))
            c.servers.push_back(s);
    }
}

std::string categories_json(const Config& c) {
    std::string s = "  \"categories\": [";
    for (std::size_t i = 0; i < c.categories.size(); ++i) {
        const Category& k = c.categories[i];
        char zf[32];
        std::snprintf(zf, sizeof(zf), "%.2f", k.zoomFactor);
        s += std::string(i ? "," : "") + "\n    {\"id\": " + q(k.id) + ", \"name\": " + q(k.name) + ", \"legacy\": " + b(k.legacy) +
             ", \"selMc\": " + q(k.selMc) + ", \"selLoader\": " + q(k.selLoader) + ", \"loaderVer\": " + q(k.loaderVer) + ", \"autoVersion\": " + b(k.autoVersion) +
             ", \"xmxMb\": " + std::to_string(k.xmxMb) + ", \"hudFps\": " + b(k.hudFps) + ", \"hudCps\": " + b(k.hudCps) +
             ", \"hudPing\": " + b(k.hudPing) + ", \"hudZoom\": " + b(k.hudZoom) + ", \"zoomKey\": " + q(k.zoomKey) +
             ", \"zoomFactor\": " + zf + ", \"analysis\": " + b(k.analysis) + ", \"quick\": [";
        for (std::size_t n = 0; n < k.quick.size(); ++n)
            s += std::string(n ? ", " : "") + "{\"key\": " + q(k.quick[n].key) + ", \"cmd\": " + q(k.quick[n].cmd) + "}";
        s += "]";
        if (!k.catalogId.empty())
            s += ", \"catalogId\": " + q(k.catalogId) + ", \"catalogSha256\": " + q(k.catalogSha256) +
                 ", \"catalogPending\": " + b(k.catalogPending);
        s += "}";
    }
    s += c.categories.empty() ? "],\n" : "\n  ],\n";
    s += "  \"activeCategory\": " + q(c.activeCategory) + ",\n";
    s += "  \"servers\": [";
    for (std::size_t i = 0; i < c.servers.size(); ++i)
        s += std::string(i ? ", " : "") + "{\"name\": " + q(c.servers[i].name) + ", \"addr\": " + q(c.servers[i].addr) +
             ", \"category\": " + q(c.servers[i].category) + "}";
    s += "],\n";
    return s;
}

const Category* category_active(const Config& c) {
    for (const auto& k : c.categories)
        if (k.id == c.activeCategory) return &k;
    return nullptr;
}

Category* category_find(Config& c, const std::string& id) {
    for (auto& k : c.categories)
        if (k.id == id) return &k;
    return nullptr;
}

void category_migrate(Config& c) {
    if (c.categories.empty()) {
        // v3 ayarları üç varsayılan kategoriye kopyalanır. PvP mevcut kurulum klasörlerini kullanır (modlar, dünyalar yerinde).
        Category pvp = from_working(c, {});
        pvp.id = "pvp", pvp.name = "PvP", pvp.legacy = true;
        Category surv = from_working(c, {});
        surv.id = "survival", surv.name = "Survival";
        Category smp = from_working(c, {});
        smp.id = "smp", smp.name = "SMP";
        c.categories = {pvp, surv, smp};
    }
    if (!category_active(c)) c.activeCategory = c.categories.front().id;
}

void category_capture(Config& c) {
    if (Category* k = category_find(c, c.activeCategory)) *k = from_working(c, *k);
}

fs::path category_root(const Config& c, const std::string& id) { return P(c.mcDir) / "photonpulse" / "categories" / id; }

void category_seed_game_dir(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to, ec);
    for (const char* f : {"options.txt", "servers.dat"}) {
        if (from.empty() || fs::exists(to / f, ec) || !fs::is_regular_file(from / f, ec)) continue;
        fs::copy_file(from / f, to / f, ec);
    }
}

bool category_apply(Config& c, const std::string& id, bool capture) {
    if (capture) category_capture(c);  // önceki kategorinin kaydedilmemiş çalışma değerleri kaybolmasın
    const Category* k = nullptr;
    for (const auto& x : c.categories)
        if (x.id == id) k = &x;
    if (!k) return false;
    c.activeCategory = id;
    c.selMc = k->selMc, c.selLoader = k->selLoader, c.selLoaderVer = k->loaderVer, c.autoVersion = k->autoVersion, c.xmxMb = k->xmxMb;
    c.hudFps = k->hudFps, c.hudCps = k->hudCps, c.hudPing = k->hudPing, c.hudZoom = k->hudZoom;
    c.zoomKey = k->zoomKey, c.zoomFactor = k->zoomFactor, c.analysis = k->analysis, c.quick = k->quick;
    c.catLegacy = k->legacy;
    if (k->legacy) {
        c.gameDir = c.homeGameDir;
        c.modsDir.clear();
    } else {
        const fs::path root = category_root(c, id);
        c.gameDir = U(root / "game");
        c.modsDir = U(root / "mods");
    }
    return true;
}

std::string category_add(Config& c, const std::string& name) {
    if (!valid_category_name(name) || static_cast<int>(c.categories.size()) >= kMaxCategories) return "";
    category_capture(c);
    Category k = category_active(c) ? *category_active(c) : Category{};
    k.id = new_id(c), k.name = name, k.legacy = false;
    k.catalogId.clear(), k.catalogSha256.clear(), k.catalogPending = false;  // katalog bağı kopyalanmaz
    c.categories.push_back(k);
    return k.id;
}

bool category_rename(Config& c, const std::string& id, const std::string& name) {
    Category* k = category_find(c, id);
    if (!k || !valid_category_name(name)) return false;
    k->name = name;
    return true;
}

bool category_remove(Config& c, const std::string& id) {
    if (c.categories.size() <= 1) return false;
    const auto it = std::find_if(c.categories.begin(), c.categories.end(), [&](const Category& k) { return k.id == id; });
    if (it == c.categories.end()) return false;
    const bool wasActive = id == c.activeCategory;
    c.categories.erase(it);
    for (auto& s : c.servers)
        if (s.category == id) s.category.clear();
    if (wasActive) category_apply(c, c.categories.front().id);
    return true;
}

bool category_move(Config& c, const std::string& id, int delta) {
    for (std::size_t i = 0; i < c.categories.size(); ++i) {
        if (c.categories[i].id != id) continue;
        const long j = static_cast<long>(i) + delta;
        if (j < 0 || j >= static_cast<long>(c.categories.size())) return false;
        std::swap(c.categories[i], c.categories[static_cast<std::size_t>(j)]);
        return true;
    }
    return false;
}

} // namespace hl

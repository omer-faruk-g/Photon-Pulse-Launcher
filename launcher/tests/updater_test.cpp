// updater_test.cpp — v6.5 otomatik güncelleme: sürüm karşılaştırma, run doğrulama, parmak izleri, zip açma,
// hazırlama, dosya değiştirme (geri alma dahil) ve sahte ağla uçtan uca akış (hazır derleme, sunucuda derleme,
// köprü yanlış dosya verirse reddetme, güncel sürüm).
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "json.h"
#include "launch.h"
#include "sha256.h"
#include "updater.h"

using namespace hl;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("HATA %s:%d %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

static std::string sha(const std::string& s) {
    Sha256 h;
    h.update(s.data(), s.size());
    return h.hex();
}
static std::string unhex(const char* h) {
    std::string o;
    for (std::size_t i = 0; h[i] && h[i + 1]; i += 2) o.push_back(static_cast<char>(std::strtol(std::string(h + i, 2).c_str(), nullptr, 16)));
    return o;
}
static void put32(std::string& s, std::uint32_t v) { for (int i = 0; i < 4; ++i) s.push_back(static_cast<char>(v >> (8 * i))); }
static void put16(std::string& s, std::uint32_t v) { for (int i = 0; i < 2; ++i) s.push_back(static_cast<char>(v >> (8 * i))); }
// Sıkıştırmasız zip (testte CRC denetlenmez: güncelleyici SHA-256 ile doğrular).
static std::string make_zip(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string out, cd;
    for (const auto& [n, d] : files) {
        const std::uint32_t off = static_cast<std::uint32_t>(out.size());
        put32(out, 0x04034b50), put16(out, 20), put16(out, 0), put16(out, 0), put32(out, 0), put32(out, 0);
        put32(out, static_cast<std::uint32_t>(d.size())), put32(out, static_cast<std::uint32_t>(d.size()));
        put16(out, static_cast<std::uint32_t>(n.size())), put16(out, 0);
        out += n + d;
        put32(cd, 0x02014b50), put16(cd, 20), put16(cd, 20), put16(cd, 0), put16(cd, 0), put32(cd, 0), put32(cd, 0);
        put32(cd, static_cast<std::uint32_t>(d.size())), put32(cd, static_cast<std::uint32_t>(d.size()));
        put16(cd, static_cast<std::uint32_t>(n.size())), put16(cd, 0), put16(cd, 0), put16(cd, 0), put16(cd, 0), put32(cd, 0), put32(cd, off);
        cd += n;
    }
    const std::uint32_t cdo = static_cast<std::uint32_t>(out.size());
    out += cd;
    put32(out, 0x06054b50), put16(out, 0), put16(out, 0), put16(out, static_cast<std::uint32_t>(files.size()));
    put16(out, static_cast<std::uint32_t>(files.size())), put32(out, static_cast<std::uint32_t>(cd.size())), put32(out, cdo), put16(out, 0);
    return out;
}
static bool wfile(const fs::path& p, const std::string& d) {
    FILE* f = std::fopen(U(p).c_str(), "wb");
    if (!f) return false;
    std::fwrite(d.data(), 1, d.size(), f);
    return std::fclose(f) == 0;
}
static std::string rfile(const fs::path& p) {
    std::string s;
    read_text(p, s);
    return s;
}

// ---- sahte ağ ----
struct Fake {
    std::map<std::string, HttpResult> get;
    std::vector<std::string> posts;
    HttpResult postReply;
    std::string zip;
    int buildPolls = 0;  // /build/<id> kaç kez "sürüyor" desin
    std::string buildUrl;
    UpdNet net() {
        UpdNet n;
        n.get = [this](const std::string& u, const std::vector<std::string>&) {
            if (!buildUrl.empty() && u == buildUrl) {
                if (buildPolls > 0) return --buildPolls, HttpResult{200, "{\"status\":\"in_progress\",\"percent\":40}", ""};
                return HttpResult{200, "{\"status\":\"completed\",\"conclusion\":\"success\",\"percent\":100}", ""};
            }
            auto it = get.find(u);
            return it == get.end() ? HttpResult{404, "", "yok"} : it->second;
        };
        n.post = [this](const std::string& u, const std::string& b, const std::vector<std::string>& h) {
            posts.push_back(u + " " + b + (h.empty() ? "" : " " + h[0]));
            return postReply;
        };
        n.download = [this](const std::string& u, const fs::path& dst, std::string& err, const std::atomic<bool>*) {
            if (u.find("/download/") == std::string::npos) return err = "adres", false;
            return wfile(dst, zip) || (err = "yazılamadı", false);
        };
        return n;
    }
};

static const char* kSha40 = "0123456789abcdef0123456789abcdef01234567";

static std::string run_json(const std::string& repo, const std::string& platform, const char* branch = "main") {
    return std::string("{\"path\":\".github/workflows/on-demand-build.yml\",\"repository\":{\"full_name\":\"") + repo +
           "\"},\"head_branch\":\"" + branch + "\",\"event\":\"workflow_dispatch\",\"status\":\"completed\",\"conclusion\":\"success\"," +
           "\"display_title\":\"PPL " + platform + " build\",\"head_sha\":\"" + kSha40 + "\"}";
}

int main() {
    // ---- sürüm ----
    CHECK(upd_compare("v6.4.0", "6.4.0") == 0);
    CHECK(upd_compare("6.4", "6.4.0") == 0);
    CHECK(upd_compare("6.4.0", "6.5.0") < 0);
    CHECK(upd_compare("6.10.0", "6.9.9") > 0);
    CHECK(upd_compare("7", "6.99") > 0);
    CHECK(upd_parse_version("inline constexpr const char* kLauncherVersion = \"v6.5.0\";\n") == "6.5.0");
    CHECK(upd_parse_version("kLauncherVersion = \"v6.5.0; rm\"") == "");
    CHECK(upd_parse_version("yok") == "");
    CHECK(upd_parse_version(std::string("kLauncherVersion = \"") + kLauncherVersion + "\"") == std::string(kLauncherVersion).substr(1));

    // ---- run doğrulama ----
    const std::string repo = "omer-faruk-g/Photon-Pulse-Launcher";
    std::string err;
    Json j;
    CHECK(json_parse(run_json(repo, "windows"), j));
    CHECK(upd_check_run(j, repo, "windows", err));
    CHECK(!upd_check_run(j, repo, "linux", err));
    CHECK(!upd_check_run(j, "baska/depo", "windows", err));
    CHECK(json_parse(run_json(repo, "windows", "dal"), j) && !upd_check_run(j, repo, "windows", err));

    // ---- parmak izleri ----
    // v7.0: macOS yalnızca bildirir; indirme/kurma makinesi burada Linux adlarıyla sınanır, macOS akışı ayrıca.
    const bool mac = upd_platform() == "macos";
    const std::string plat = mac ? "linux" : upd_platform();
    CHECK(plat == "linux" || plat == "windows");
    const std::string L = plat == "windows" ? "HybridLauncher.exe" : "HybridLauncher", G = plat == "windows" ? "pplg.exe" : "pplg";
    const std::string jar = "hybridengine-9.9.0.jar";
    const std::string dL = "yeni launcher", dG = "yeni pplg", dJ = "yeni jar";
    const std::string ann = "[{\"title\":\"SHA256\",\"message\":\"" + L + " " + sha(dL) + "\"},{\"title\":\"SHA256\",\"message\":\"" + G + " " + sha(dG) +
                            "\"},{\"title\":\"SHA256\",\"message\":\"" + jar + " " + sha(dJ) + "\"},{\"title\":\"SHA256\",\"message\":\"../kotu " + sha(dJ) +
                            "\"},{\"title\":\"baska\",\"message\":\"x " + sha(dJ) + "\"}]";
    auto sums = upd_parse_sums(ann);
    CHECK(sums.size() == 3 && sums[L] == sha(dL) && !sums.count("../kotu"));
    std::vector<std::string> names;
    CHECK(upd_required_files(plat, sums, names, err) && names.size() == 3);
    auto two = sums;
    two["hybridengine-1.0.0.jar"] = sha("x");
    CHECK(!upd_required_files(plat, two, names, err));

    std::error_code ec;
    const fs::path base = fs::temp_directory_path() / "ppl_updater_test";
    fs::remove_all(base, ec);
    fs::create_directories(base);

    // ---- zip (deflate + yerel Zip64 ek alanı, Python zipfile çıktısı) ----
    const std::string pyzip = unhex(
        "504b03042d00000008000000210062770813ffffffffffffffff05001400612e747874010010001a0400000000000020000000000000000b08f051482fcd4b4e"
        "cdc949cd4d5528492d2ec9540818151c151c151cd98200504b0304140000000800127a8e5d839684b0070000001e00000005000000622e62696e63606462c08d"
        "00504b01022d032d00000008000000210062770813200000001a040000050000000000000000000000800100000000612e747874504b01021403140000000800"
        "127a8e5d839684b0070000001e000000050000000000000000000000800157000000622e62696e504b0506000000000200020066000000810000000000");
    CHECK(wfile(base / "py.zip", pyzip));
    CHECK(upd_zip_extract(base / "py.zip", {{"a.txt", "5eac97d96e7a56682a074a8679e2d97ef320392fcd0022c2c66ade75e67ddf47"},
                                            {"b.bin", "bf173d86ef404a6c6234c9545a2c42b495a2747af7729c9a718d52eb859805e2"}},
                          base / "py", err));
    CHECK(rfile(base / "py" / "a.txt").size() == 1050);
    CHECK(!upd_zip_extract(base / "py.zip", {{"a.txt", sha("baska")}}, base / "py2", err));  // yanlış parmak izi
    CHECK(!upd_zip_extract(base / "py.zip", {{"yok.txt", sha("")}}, base / "py3", err));

    // ---- uçtan uca (sahte ağ) ----
    const UpdEndpoints ep;  // varsayılan uçlar; ağ sahte
    {  // macOS: yeni sürüm yalnızca bildirilir, köprüye istek ve hazırlık yok
        Fake f;
        f.get[ep.raw + "/" + repo + "/main/launcher/src/launch.h"] = {200, "kLauncherVersion = \"v9.9.0\";", ""};
        UpdHooks hm;
        hm.pollSeconds = 0;
        const UpdStatus r = upd_run_once(f.net(), ep, "macos", "v6.4.0", base / "umac", hm);
        CHECK(r.state == UpdState::Available && r.version == "9.9.0");
        CHECK(f.posts.empty() && !fs::exists(base / "umac" / "staged", ec));
    }
    if (mac) {  // hazırlanan güncelleme platforma bağlı (upd_read_stage): macOS'ta Linux paketiyle sınanamaz
        fs::remove_all(base, ec);
        std::printf(g_fail ? "updater: %d hata\n" : "updater: tum testler gecti (%d hata)\n", g_fail);
        return g_fail ? 1 : 0;
    }
    const std::string rawMain = ep.raw + "/" + repo + "/main/launcher/src/launch.h";
    const std::string rawSha = ep.raw + "/" + repo + "/" + kSha40 + "/launcher/src/launch.h";
    const std::string runUrl = ep.api + "/repos/" + repo + "/actions/runs/777";
    const std::string q = "?platform=" + plat;
    auto github = [&](Fake& f) {
        f.get[rawSha] = {200, "kLauncherVersion = \"v9.9.0\";\n", ""};
        f.get[runUrl] = {200, run_json(repo, plat), ""};
        f.get[runUrl + "/jobs?per_page=50"] = {200, "{\"jobs\":[{\"id\":4242,\"name\":\"Package\",\"conclusion\":\"success\"}]}", ""};
        f.get[ep.api + "/repos/" + repo + "/check-runs/4242/annotations?per_page=50"] = {200, ann, ""};
    };
    UpdHooks h;
    h.pollSeconds = 0;
    const fs::path root = base / "update";

    {  // güncel
        Fake f;
        f.get[rawMain] = {200, std::string("kLauncherVersion = \"") + kLauncherVersion + "\";", ""};
        const UpdStatus r = upd_run_once(f.net(), ep, plat, kLauncherVersion, root, h);
        CHECK(r.state == UpdState::Latest);
        CHECK(f.posts.empty());
    }
    {  // köprü dosyayı değiştirdi: GitHub parmak izleri tutmaz -> reddedilir, hazırlanmaz
        Fake f;
        f.get[rawMain] = {200, "kLauncherVersion = \"v9.9.0\";", ""};
        f.get[ep.bridge + "/latest" + q] = {200, "{\"id\":777}", ""};
        github(f);
        f.zip = make_zip({{L, "zararli"}, {G, dG}, {jar, dJ}});
        const UpdStatus r = upd_run_once(f.net(), ep, plat, "v6.4.0", root, h);
        CHECK(r.state == UpdState::Failed);
        CHECK(!fs::exists(root / "staged", ec));
    }
    {  // hazır derleme yok: sunucuda derlenir, beklenir, indirilir
        Fake f;
        f.get[rawMain] = {200, "kLauncherVersion = \"v9.9.0\";", ""};
        f.get[ep.bridge + "/latest" + q] = {200, "{\"sums\":{}}", ""};
        f.postReply = {200, "{\"id\":777,\"reused\":false}", ""};
        f.buildUrl = ep.bridge + "/build/777" + q;
        f.buildPolls = 2;
        github(f);
        f.zip = make_zip({{L, dL}, {G, dG}, {jar, dJ}, {"BUILD-INFO.txt", "x"}});
        int building = 0;
        UpdHooks h2 = h;
        h2.report = [&](const UpdStatus& s) { building += s.state == UpdState::Building; };
        const UpdStatus r = upd_run_once(f.net(), ep, plat, "v6.4.0", root, h2);
        CHECK(r.state == UpdState::Ready);
        CHECK(r.version == "9.9.0");
        CHECK(f.posts.size() == 1 && f.posts[0].find("\"platform\":\"" + plat + "\"") != std::string::npos &&
              f.posts[0].find("Origin: https://omer-faruk-g.github.io") != std::string::npos);
        CHECK(building >= 3);
        CHECK(!fs::exists(root / "staged" / "BUILD-INFO.txt", ec));  // yalnızca parmak izli dosyalar
        // ikinci denetim: zaten hazır, indirme yok
        Fake g;
        g.get[rawMain] = {200, "kLauncherVersion = \"v9.9.0\";", ""};
        CHECK(upd_run_once(g.net(), ep, plat, "v6.4.0", root, h).state == UpdState::Ready);
    }
    {  // saatlik sınır
        Fake f;
        f.get[rawMain] = {200, "kLauncherVersion = \"v9.9.1\";", ""};
        f.postReply = {429, "{\"error\":\"limit\"}", ""};
        CHECK(upd_run_once(f.net(), ep, plat, "v6.4.0", base / "u2", h).state == UpdState::Failed);
    }

    // ---- hazırlanan güncelleme + dosya değiştirme ----
    StagedUpdate s;
    CHECK(upd_read_stage(root / "staged", s, err));
    CHECK(s.version == "9.9.0" && s.runId == "777" && s.files.size() == 3);
    const fs::path exeDir = base / "Masaustu", engine = base / "mc" / "photonpulse" / "engine";
    fs::create_directories(exeDir);
    CHECK(wfile(exeDir / "PPL.exe", "eski launcher") && wfile(exeDir / P(G), "eski pplg"));
    std::string log;
    CHECK(upd_apply(s, exeDir, "PPL.exe", engine, log, err));  // kullanıcı exe'yi yeniden adlandırmış
    CHECK(rfile(exeDir / "PPL.exe") == dL);
    CHECK(rfile(exeDir / P(G)) == dG);
    CHECK(rfile(engine / P(jar)) == dJ);
    CHECK(fs::exists(exeDir / "PPL.exe.old", ec) || !is_windows());
    upd_cleanup_old(exeDir);
    CHECK(!fs::exists(exeDir / "HybridLauncher.old", ec));
    // bozulmuş hazır dosya reddedilir
    CHECK(wfile(root / "staged" / P(jar), "degisti"));
    CHECK(!upd_read_stage(root / "staged", s, err));
#ifndef _WIN32
    // geri alma: pplg yazılamazsa launcher eski haline döner
    CHECK(wfile(root / "staged" / P(jar), dJ) && upd_read_stage(root / "staged", s, err));
    CHECK(wfile(exeDir / "PPL.exe", "eski launcher"));
    fs::remove(exeDir / P(G), ec);
    fs::create_directories(exeDir / P(G) / "dolu");  // aynı adda dolu klasör: rename başarısız
    CHECK(!upd_apply(s, exeDir, "PPL.exe", engine, log, err));
    CHECK(rfile(exeDir / "PPL.exe") == "eski launcher");
#endif

    fs::remove_all(base, ec);
    std::printf(g_fail ? "updater: %d hata\n" : "updater: tum testler gecti (%d hata)\n", g_fail);
    return g_fail ? 1 : 0;
}

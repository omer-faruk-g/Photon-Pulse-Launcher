// loader_forge.cpp — bkz. loader_forge.h
#include "loader_forge.h"

#include <algorithm>
#include <cctype>

#include "json.h"
#include "net.h"
#include "sha256.h"
#include "versions.h"
#include "zipread.h"

namespace hl {
namespace {

std::vector<int> nums(const std::string& v) {  // "21.1.77-beta" -> 21 1 77
    std::vector<int> out;
    int cur = 0;
    bool any = false;
    for (char c : v.substr(0, v.find('-'))) {
        if (std::isdigit(static_cast<unsigned char>(c))) cur = cur * 10 + (c - '0'), any = true;
        else if (c == '.') out.push_back(cur), cur = 0, any = false;
    }
    if (any) out.push_back(cur);
    return out;
}
bool newer(const std::string& a, const std::string& b) { return nums(a) > nums(b); }

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

} // namespace

std::string neoforge_prefix(const std::string& mc) {
    const std::vector<int> n = nums(mc);
    if (n.empty()) return "";
    if (n[0] == 1) {
        if (n.size() < 2) return "";
        return std::to_string(n[1]) + "." + std::to_string(n.size() > 2 ? n[2] : 0) + ".";
    }
    // 26.1 -> 26.1.0. ; 26.1.2 -> 26.1.2.
    return std::to_string(n[0]) + "." + std::to_string(n.size() > 1 ? n[1] : 0) + "." + std::to_string(n.size() > 2 ? n[2] : 0) + ".";
}

std::string neoforge_pick(const std::string& text, const std::string& mc) {
    Json j;
    if (!json_parse(text, j)) return "";
    const std::string pre = neoforge_prefix(mc);
    if (pre.empty()) return "";
    std::string stable, beta;
    for (const Json& v : j["versions"].a) {
        const std::string s = v.str();
        if (s.compare(0, pre.size(), pre) != 0) continue;
        if (s.find('-') == std::string::npos) {
            if (stable.empty() || newer(s, stable)) stable = s;
        } else if (beta.empty() || newer(s, beta)) {
            beta = s;
        }
    }
    return stable.empty() ? beta : stable;
}

std::string forge_pick(const std::string& text, const std::string& mc) {
    Json j;
    if (!json_parse(text, j)) return "";
    const std::string r = j["promos"][(mc + "-recommended").c_str()].str();
    return r.empty() ? j["promos"][(mc + "-latest").c_str()].str() : r;
}

std::string forge_installer_url(const std::string& loader, const std::string& mc, const std::string& ver) {
    if (loader == "neoforge")
        return "https://maven.neoforged.net/releases/net/neoforged/neoforge/" + ver + "/neoforge-" + ver + "-installer.jar";
    const std::string full = mc + "-" + ver;
    return "https://maven.minecraftforge.net/net/minecraftforge/forge/" + full + "/forge-" + full + "-installer.jar";
}

std::string forge_profile_id(const std::string& text) {
    Json j;
    if (!json_parse(text, j)) return "";
    std::string id = j["version"].str();
    if (id.empty()) id = j["install"]["target"].str();
    // Kimlik klasör adı olur: yol ayıracı ya da ".." içeremez.
    if (id.empty() || id.find_first_of("/\\:") != std::string::npos || id.find("..") != std::string::npos) return "";
    return id;
}

bool forge_install(const fs::path& mcDir, const std::string& mc, const std::string& loader, const std::string& verIn,
                   const std::string& javaComponent, Job& job, std::string& err) {
    const bool neo = loader == "neoforge";
    const char* label = neo ? "NeoForge" : "Forge";
    const std::string pplId = profile_id(loader, mc);
    const fs::path pplJson = mcDir / "versions" / pplId / (pplId + ".json");
    std::string ver = verIn;

    // 1) Sürüm: verilmediyse önerilen.
    if (ver.empty()) {
        job.stage(std::string(label) + " sürüm listesi");
        const HttpResult r = http_get(neo ? "https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge"
                                          : "https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json");
        if (!r.ok()) return err = std::string(label) + " sürüm listesi alınamadı: " + (r.err.empty() ? "HTTP " + std::to_string(r.status) : r.err), false;
        ver = neo ? neoforge_pick(r.body, mc) : forge_pick(r.body, mc);
        if (ver.empty()) return err = std::string(label) + " bu Minecraft sürümü için yok: " + mc, false;
    }

    // 2) Aynı sürüm kuruluysa kurucu çalışmaz.
    std::string text;
    Json have;
    if (read_text(pplJson, text) && json_parse(text, have) && have["pplLoaderVer"].str() == ver) {
        const std::string parent = have["inheritsFrom"].str();
        std::error_code ec;
        if (!parent.empty() && fs::exists(mcDir / "versions" / parent / (parent + ".json"), ec)) {
            job.log(std::string(label) + " " + ver + " zaten kurulu (" + pplId + ")");
            return true;
        }
    }

    // 3) Kurucu: yalnızca resmi maven'den, .sha1 ile doğrulanır.
    job.stage(std::string(label) + " kurucusu indiriliyor (" + ver + ")");
    const std::string url = forge_installer_url(loader, mc, ver);
    const HttpResult sh = http_get(url + ".sha1");
    const std::string sha1 = sh.ok() ? trim(sh.body).substr(0, 40) : "";
    if (sha1.size() != 40) return err = std::string(label) + " kurucusunun SHA-1 özeti alınamadı", false;
    const fs::path dir = mcDir / "photonpulse" / "installers";
    const fs::path inst = dir / (std::string(neo ? "neoforge-" : "forge-") + mc + "-" + ver + "-installer.jar");
    NetPolicy pol;
    pol.pinHost = neo ? "neoforged.net" : "minecraftforge.net";
    pol.maxBytes = 64u << 20;
    std::error_code ec;
    if (!(fs::exists(inst, ec) && sha1_file(inst) == sha1) && !http_download(url, inst, sha1, err, &job.cancel, &pol)) return false;

    ZipReader z;
    std::string prof;
    if (!z.open_file(inst, err) || !z.read("install_profile.json", prof, 8u << 20))
        return err = std::string(label) + " kurucusu okunamadı (install_profile.json)", false;
    const std::string forgeId = forge_profile_id(prof);
    if (forgeId.empty()) return err = std::string(label) + " kurucusunda profil kimliği yok", false;

    // 4) Kurucu bir launcher_profiles.json bekler (resmi launcher yoksa boş bir tane).
    if (!fs::exists(mcDir / "launcher_profiles.json", ec) && !write_text(mcDir / "launcher_profiles.json", "{\n  \"profiles\": {}\n}\n"))
        return err = "launcher_profiles.json yazılamadı", false;

    // 5) Başsız kurulum. Java: bu Minecraft sürümünün Mojang Java'sı (version_install kurdu), yoksa PATH.
    std::string java = runtime_java(mcDir, javaComponent);
    if (!java.empty() && is_windows()) {  // javaw çıktı vermez; kurucu günlüğü için java.exe
        const fs::path j = P(java).parent_path() / "java.exe";
        if (fs::exists(j, ec)) java = U(j);
    }
    if (java.empty()) java = find_in_path(is_windows() ? "java.exe" : "java");
    if (java.empty()) return err = "Java bulunamadı (" + javaComponent + ")", false;
    job.stage(std::string(label) + " kuruluyor (1-3 dk)");
    const fs::path log = data_file("forge_install.log");
    ProcHandle h = 0;
    const long pid = spawn_detached({java, "-jar", U(inst), "--installClient", U(mcDir)}, dir, log, err, false, &h);
    if (!pid) return err = std::string(label) + " kurucusu başlatılamadı: " + err, false;
    int code = -1;
    if (!wait_process_for(h, 15 * 60 * 1000, code)) return err = std::string(label) + " kurucusu 15 dakikada bitmedi", false;
    if (code != 0 || !fs::exists(mcDir / "versions" / forgeId / (forgeId + ".json"), ec))
        return err = std::string(label) + " kurulamadı (çıkış " + std::to_string(code) + "), ayrıntı: " + U(log), false;

    // 6) PPL ince profili: kendi kimliği ve klasörü, her şey kurucunun profilinden miras.
    const std::string thin = "{\n  \"id\": \"" + json_escape(pplId) + "\",\n  \"inheritsFrom\": \"" + json_escape(forgeId) +
                             "\",\n  \"type\": \"release\",\n  \"pplLoader\": \"" + loader + "\",\n  \"pplLoaderVer\": \"" +
                             json_escape(ver) + "\"\n}\n";
    if (!write_text(pplJson, thin)) return err = "Profil yazılamadı: " + pplId, false;
    fs::create_directories(mcDir / "versions" / pplId / "mods", ec);
    job.log(std::string(label) + " " + ver + " kuruldu (" + forgeId + " -> " + pplId + ", HybridEngine'siz)");
    return true;
}

namespace {
const bool kRegistered = (set_forge_installer(&forge_install), true);  // versions.cpp çağırır
}

} // namespace hl

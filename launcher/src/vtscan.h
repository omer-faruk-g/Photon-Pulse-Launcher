// vtscan.h — v3.2 VirusTotal köprüsü (mod tarayıcısına ek). Mod klasöründeki (<mcDir>/photonpulse/mods) jar'lar
// OYNA'da, eşitlemeden önce Modrinth'te SHA-512 ile aranır. Bulunamayan jar için kullanıcıya sorulur; "Evet" ise
// SHA-256 yerelde hesaplanır ve https://www.virustotal.com/gui/file/<sha256> kullanıcının varsayılan tarayıcısında açılır.
// Geliştirici API anahtarı ya da launcher'a ait sunucu yok: Modrinth'in herkese açık version_files uç noktası
// kullanıcının PC'sinden çağrılır, VirusTotal yalnızca kullanıcının tarayıcısında açılır.
// Bekletilen jar <mod klasörü>/.hold/ altına taşınır (tarayıcı alt klasörleri okumaz, profile eşitlenmez); karar
// verilince geri ("Modu Onayla") ya da .disabled/ altına ("Devre Dışı Bırak") taşınır.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "platform.h"

namespace hl {

struct VtJar {
    fs::path    path;
    std::string name, sha256, sha512;
};

// sha512 listesinden Modrinth'te kayıtlı olanları known'a ekler. Ağ/API hatasında false + err.
using VtLookup = std::function<bool(const std::vector<std::string>& sha512, std::set<std::string>& known, std::string& err)>;
using VtHashCache = std::map<std::string, std::pair<std::string, std::string>>;  // "yol|boyut|zaman" -> (sha256, sha512)

struct VtScanJob {
    fs::path              dir;          // kullanıcı mod klasörü
    std::set<std::string> approved;     // launcher.json approvedMods (SHA-256)
    std::set<std::string> knownSha512;  // bu oturumda Modrinth'te bulunanlar (yeniden sorulmaz)
    VtHashCache           hashCache;
};

struct VtScanResult {
    std::vector<VtJar>    unverified;    // Modrinth'te SHA-512'si bulunamayan, onaylanmamış jar'lar
    int                   checked = 0;   // taranan (onaylılar hariç) jar sayısı
    bool                  lookupFailed = false;
    std::string           err;
    std::set<std::string> knownSha512;
    VtHashCache           hashCache;
};

// Bloklar (dosya okuma + ağ): Job içinde çalıştır. lookup boşsa modrinth_known kullanılır.
VtScanResult vt_scan(const VtScanJob& job, const VtLookup& lookup = {});

bool        modrinth_known(const std::vector<std::string>& sha512, std::set<std::string>& known, std::string& err);
std::string modrinth_hashes_body(const std::vector<std::string>& sha512);
bool        modrinth_parse_known(const std::string& resp, const std::vector<std::string>& asked, std::set<std::string>& known,
                                 std::string& err);

bool        is_sha256_hex(const std::string& s);
std::string virustotal_url(const std::string& sha256);       // geçersiz özetse ""
bool        open_in_browser(const std::string& url, std::string& err);  // yalnızca https://

fs::path           vt_hold_dir(const fs::path& dir);  // <dir>/.hold
std::vector<VtJar> vt_list_held(const fs::path& dir);
bool vt_hold(const fs::path& dir, VtJar& jar, std::string& err);     // <dir> -> .hold/ (jar.path güncellenir)
bool vt_release(const fs::path& dir, VtJar& jar, std::string& err);  // .hold/ -> <dir> ("Modu Onayla")
bool vt_disable(const fs::path& dir, VtJar& jar, std::string& err);  // .hold/ -> .disabled/ ("Devre Dışı Bırak")

} // namespace hl

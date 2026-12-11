// modscan.h — mod tarayıcısı: dış kaynaklı jar'ları Modrinth'te SHA-512 ile arar, bulunamayanları VirusTotal'a yönlendirir.
// API anahtarı ya da launcher'a ait sunucu yok: Modrinth'in herkese açık version_files uç noktası kullanıcının PC'sinden
// çağrılır; VirusTotal yalnızca kullanıcının kendi tarayıcısında https://www.virustotal.com/gui/file/<sha256> olarak açılır.
// Bekletilen jar'lar mods/.hybrid_hold/ altına taşınır (Fabric alt klasörleri yüklemez); karar verilince geri/dışarı taşınır.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct ModJar {
    fs::path    path;
    std::string name, sha256, sha512;
};

// sha512 listesinden Modrinth'te kayıtlı olanları known'a ekler. Ağ/API hatasında false + err.
using ModLookup = std::function<bool(const std::vector<std::string>& sha512, std::set<std::string>& known, std::string& err)>;

struct ModScanJob {
    fs::path                                     game;
    std::set<std::string>                        approved;     // launcher.json approvedMods (SHA-256)
    std::set<std::string>                        knownSha512;  // bu oturumda Modrinth'te bulunanlar (tekrar sorulmaz)
    std::map<std::string, std::pair<std::string, std::string>> hashCache;  // "yol|boyut|zaman" -> (sha256, sha512)
};

struct ModScanResult {
    std::vector<ModJar>   unverified;  // Modrinth'te SHA-512'si bulunamayan, onaylanmamış jar'lar
    int                   checked = 0; // taranan (onaylılar hariç) jar sayısı
    bool                  lookupFailed = false;
    std::string           err;
    std::set<std::string> knownSha512;
    std::map<std::string, std::pair<std::string, std::string>> hashCache;
};

// Bloklar (dosya okuma + ağ): arka plan iş parçacığında çalıştır. lookup boşsa modrinth_lookup kullanılır.
ModScanResult mod_scan(const ModScanJob& job, const ModLookup& lookup = {});

bool        modrinth_lookup(const std::vector<std::string>& sha512, std::set<std::string>& known, std::string& err);
std::string modrinth_request_body(const std::vector<std::string>& sha512);
bool        modrinth_parse_known(const std::string& resp, const std::vector<std::string>& asked, std::set<std::string>& known,
                                 std::string& err);

bool        is_sha256_hex(const std::string& s);
std::string virustotal_url(const std::string& sha256);  // geçersiz özetse ""

fs::path            mod_hold_dir(const fs::path& game);  // <game>/mods/.hybrid_hold
std::vector<ModJar> mod_list_held(const fs::path& game);
bool mod_hold(const fs::path& game, ModJar& jar, std::string& err);     // mods/ -> .hybrid_hold/ (jar.path güncellenir)
bool mod_release(const fs::path& game, ModJar& jar, std::string& err);  // .hybrid_hold/ -> mods/ ("Modu Onayla")
bool mod_disable(const fs::path& game, ModJar& jar, std::string& err);  // .hybrid_hold/ -> .hybrid_disabled/ ("Devre Dışı Bırak")

} // namespace hl

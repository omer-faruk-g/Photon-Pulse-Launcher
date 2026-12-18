// packstore.h — v7.4 Mağaza genişletmesi: kaynak paketi, shader ve veri paketi (Modrinth) + CurseForge kaynağı.
//
// Modrinth (anahtarsız, modstore.h ile aynı API):
//   kaynak paketi  project_type:resourcepack, yükleyici "minecraft"        -> <oyun>/resourcepacks/
//   shader         project_type:shader, yükleyici iris | optifine | canvas -> <oyun>/shaderpacks/ (Iris gerekir)
//   veri paketi    project_type:datapack, yükleyici "datapack"            -> <oyun>/saves/<dünya>/datapacks/
// CurseForge (resmi API v1, anahtar gerekir: launcher.json cfApiKey ya da derlemeye gömülü PPL_CF_API_KEY):
//   gameId 432, sınıflar: mod 6, kaynak paketi 12, shader 6552, veri paketi 6945. Dosya SHA-1 ile doğrulanır,
//   yazar üçüncü taraf dağıtımı kapattıysa (downloadUrl boş) proje sayfası açılır.
// Her dosya önce .ppl_dl/ altına iner, özeti tutmazsa silinir. Yalnızca kullanıcı "Kur"a basınca, Job içinde.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "job.h"
#include "net.h"
#include "platform.h"

namespace hl {

enum class PackKind { Mod = 0, ResourcePack, Shader, DataPack };
const char* pack_kind_modrinth(PackKind k);  // mod | resourcepack | shader | datapack
int         pack_kind_cf_class(PackKind k);  // 6 | 12 | 6552 | 6945
std::string pack_loaders_json(PackKind k, const std::string& modLoader);

struct PackHit {
    std::string id, title, desc, author, url;  // url: proje sayfası
    long long   downloads = 0;
    long long   cfFileId = 0;  // CurseForge: bu sürüm için en yeni dosya (arama yanıtından)
};

struct PackFileRef {
    std::string url, name, sha1, sha512;  // CF'de sha512 yok
    long long   size = 0;
};

// ---- Modrinth ----
std::string pack_search_url(PackKind k, const std::string& query, const std::string& mc, int offset);
std::string pack_versions_url(PackKind k, const std::string& project, const std::string& mc);
bool        pack_pick_version(PackKind k, const std::string& body, const std::string& mc, PackFileRef& out, std::string& err);
// Dosya adı (zip; mod için jar), https + cdn.modrinth.com, sha1 + sha512.
bool        pack_safe_modrinth(PackKind k, const PackFileRef& f, std::string& err);

// ---- CurseForge ----
int         cf_loader_type(const std::string& loader);  // forge 1, fabric 4, quilt 5, neoforge 6, diğer 0
std::string cf_search_url(PackKind k, const std::string& query, const std::string& mc, const std::string& loader, int offset);
bool        cf_parse_search(const std::string& body, const std::string& mc, std::vector<PackHit>& hits, int& total, std::string& err);
std::string cf_file_url(const std::string& modId, long long fileId);
// Dosya yanıtı: ad, adres, SHA-1. downloadUrl boşsa (dağıtım kapalı) false + err "manual".
bool        cf_parse_file(const std::string& body, PackFileRef& out, std::string& err);
bool        pack_safe_cf(PackKind k, const PackFileRef& f, std::string& err);  // https + forgecdn.net, sha1

// Hedef klasör (oyun klasörüne göre). Veri paketi için dünya adı gerekir (boşsa "").
fs::path pack_dest_dir(PackKind k, const fs::path& gameDir, const fs::path& modsDir, const std::string& world);
// <oyun>/saves altındaki dünyalar (level.dat olan klasörler), ada göre.
std::vector<std::string> pack_worlds(const fs::path& gameDir);

struct PackNet {
    std::function<HttpResult(const std::string& url, const std::vector<std::string>& headers)> get;
    std::function<bool(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err)> download;
};
// İndir + doğrula + taşı (dosya zaten aynı özetle varsa indirmez). pinHost: modrinth.com ya da forgecdn.net.
bool pack_fetch(const PackNet& net, const PackFileRef& f, const fs::path& dir, const std::string& pinHost, Job* job, std::string& err);

// Arayüz durumu (App'te tek kopya; page_packs.cpp).
struct PackUi {
    int         kind = 0;         // PackKind
    int         source = 0;       // 0 Modrinth, 1 CurseForge
    char        query[128] = {0};
    std::string lastSent;
    double      editAt = -1;
    std::vector<PackHit> hits;
    int         total = 0;
    std::string err;
    int         world = 0;        // veri paketi hedef dünyası
    char        keyBuf[96] = {0}; // CurseForge anahtarı girişi
    Job         job;              // yalnızca arama
};

} // namespace hl

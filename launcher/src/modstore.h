// modstore.h — v3.3 launcher içi Modrinth mağaza ve güncelleyici. Herkese açık Modrinth API v2 (anahtar yok):
//   arama      GET  /v2/search (facets: project_type:mod, versions:<mc>, categories:<loader>)
//   sürüm      GET  /v2/project/{id}/version?loaders=[..]&game_versions=[..]  (en yeni "release", yoksa en yeni)
//   kurulu     POST /v2/version_files            (mod klasörlerindeki jar'ların SHA-512'leri -> proje kimlikleri)
//   güncelleme POST /v2/version_files/update     (tek istekte tüm jar'lar)
// İndirilen her dosya önce <mod klasörü>/.ppl_dl/ altına iner, SHA-1 (indirirken) ve SHA-512 (Modrinth'in verdiği)
// doğrulanınca <mcDir>/photonpulse/mods'a taşınır. "required" bağımlılıklar özyinelemeli kurulur (zaten kurulu olan
// proje ya da mod kimliği atlanır). Güncellenen eski jar <mod klasörü>/.ppl_old/ altına taşınır (geri alınabilir).
// Yalnızca launcher'da, kullanıcı bir düğmeye basınca Job içinde çalışır; oyun sürecine girmez.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "job.h"
#include "net.h"
#include "platform.h"

namespace hl {

struct StoreHit {
    std::string id, slug, title, desc, author;
    long long   downloads = 0;
};

struct StoreFile {
    std::string url, name, sha1, sha512;
};

struct StoreVersion {
    std::string id, projectId, number, type;
    std::vector<std::string> gameVersions, loaders;
    StoreFile file;  // birincil dosya
    std::vector<std::pair<std::string, std::string>> deps;  // required: (project_id, version_id), biri boş olabilir
};

// Ağ katmanı (testlerde sahte). Boş alanlar gerçek http_get / http_post / http_download kullanır.
struct StoreNet {
    std::function<HttpResult(const std::string& url)> get;
    std::function<HttpResult(const std::string& url, const std::string& json)> post;
    std::function<bool(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err)> download;
};

std::string store_loaders_json(const std::string& loader);  // fabric -> ["fabric"], quilt -> ["quilt","fabric"]
std::string store_search_url(const std::string& query, const std::string& mc, const std::string& loader, int offset);
bool        store_parse_search(const std::string& body, std::vector<StoreHit>& hits, int& total, std::string& err);
std::string store_versions_url(const std::string& project, const std::string& mc, const std::string& loader);
// Sürüm listesinden (en yeniden eskiye) uyumlu en yeni kararlı sürüm; kararlı yoksa en yeni.
bool store_pick_version(const std::string& body, const std::string& mc, const std::string& loader, StoreVersion& out,
                        std::string& err);
bool store_safe_file(const StoreFile& f, std::string& err);  // dosya adı + cdn.modrinth.com + özetler

struct StoreInstalled {
    std::set<std::string>              projects;  // Modrinth proje kimlikleri (SHA-512 eşleşmesi)
    std::set<std::string>              modIds;    // jar'ların sağladığı mod kimlikleri (fabric.mod.json)
    std::map<std::string, std::string> userJars;  // kullanıcı mod klasörü: sha512 -> dosya adı
};
// dirs[0] kullanıcı mod klasörü (güncellenebilir), diğerleri yalnızca "kurulu mu" için (profil modları).
bool store_scan_installed(const StoreNet& net, const std::vector<fs::path>& dirs, StoreInstalled& out, std::string& err);

struct StoreInstallResult {
    std::vector<std::string> installed;  // dosya adları
    std::vector<std::string> skipped;    // zaten kurulu bağımlılıklar
};
// project: proje kimliği ya da slug. inst kurulanlarla güncellenir.
bool store_install(const StoreNet& net, const fs::path& userDir, StoreInstalled& inst, const std::string& project,
                   const std::string& mc, const std::string& loader, Job* job, StoreInstallResult& res, std::string& err);

struct StoreUpdate {
    std::string  oldFile, oldSha512;
    StoreVersion ver;
};
bool store_check_updates(const StoreNet& net, const StoreInstalled& inst, const std::string& mc, const std::string& loader,
                         std::vector<StoreUpdate>& out, std::string& err);
bool store_apply_update(const StoreNet& net, const fs::path& userDir, const StoreUpdate& u, std::string& err);

// Arayüz durumu (App::store). Arama kendi Job'unda koşar: OYNA'yı ve ana işi bekletmez.
struct StoreUi {
    char        query[128] = {0};
    std::string lastSent;          // son aranan "sorgu|mc|loader|offset"
    double      editAt = -1;       // son tuş vuruşu (ImGui zamanı); 400 ms sonra aranır
    std::vector<StoreHit> hits;
    int         total = 0, offset = 0;
    std::string err;
    StoreInstalled inst;
    bool        instLoaded = false;
    std::vector<StoreUpdate> updates;
    bool        updatesChecked = false;
    Job         job;  // yalnızca arama
};

} // namespace hl

// catalog.h — v4.1 Katalog Pazarı: sıfır depolamalı paket kataloğu (bkz. docs/catalog-format.md).
// Katalog ayrı bir GitHub deposunda (omer-faruk-g/PPL-Catalog) yalnızca JSON tutar, hiçbir jar barındırmaz:
//   catalog-index.json         tüm paket kartları + her manifestin SHA-256'sı (Actions botu üretir)
//   packs/<id>.pplpack.json    kurulum manifesti: mod başına cdn.modrinth.com adresi + boyut + SHA-1/SHA-512/SHA-256
// Güven zinciri: index -> manifest (SHA-256) -> jar (SHA-512 + SHA-256, yalnızca cdn.modrinth.com). Manifest sha1 ve
// sha512 taşıdığı için kayıpsız olarak modrinth.index.json (mrpack) biçimine çevrilebilir.
// Ağ yalnızca launcher'da, kullanıcı sekmeyi açınca ya da Kur'a basınca kullanılır; oyun açıkken hiçbir iş yapılmaz.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "category.h"
#include "job.h"
#include "net.h"
#include "platform.h"

namespace hl {

constexpr const char* kCatalogRepo = "omer-faruk-g/PPL-Catalog";
constexpr const char* kCatalogCdnHost = "modrinth.com";  // indirme yönlendirmeleri bu alanın dışına çıkamaz
constexpr int         kCatMaxMods = 150;
constexpr std::size_t kCatMaxManifest = 96 * 1024;
constexpr std::size_t kCatMaxIndex = 512 * 1024;
constexpr std::size_t kCatMaxIssueUrl = 6000;  // GitHub uzun adreslerde 414 verir

// Etiketler: pvp | survival | smp | lowend (Düşük Sistem) | mobile
extern const char* const kCatalogTags[5];
bool        catalog_valid_tag(const std::string& tag);
const char* catalog_tag_name(const std::string& tag);  // T() ile çevrilmiş ad

struct CatalogBench {
    double      avgFps = 0, low1Fps = 0;
    std::string gpu;
    bool        any() const { return avgFps > 0; }
};

// v7.7 topluluk ölçümü: ekran kartı başına medyan (PPL-Catalog fps/<paket>.json'dan bot üretir).
struct CatalogFps {
    std::string gpu, key;  // key: catalog_gpu_key(gpu)
    double      avg = 0, low1 = 0;
    int         n = 0;     // ölçüm sayısı
};

struct CatalogEntry {
    std::string  id, name, author, tag, mc, loader, manifest, sha256, updated;
    int          mods = 0;
    long long    bytes = 0;
    CatalogBench bench;
    std::vector<CatalogFps> fps;  // v7.7
    bool         broken = false;  // haftalık kontrolde Modrinth'ten silinmiş bir sürüm bulundu
};

struct CatalogIndex {
    std::string               updated;
    std::vector<CatalogEntry> packs;
};

struct CatalogMod {
    std::string name, project, version, file, url, sha1, sha512, sha256;
    long long   size = 0;
};

struct CatalogPack {
    std::string id, name, author, description, tag, mc, loader = "fabric", loaderVersion;
    int         xmxMb = 4096;
    bool        hudFps = true, hudCps = false, hudPing = false, hudZoom = false;
    std::string zoomKey = "C";
    float       zoomFactor = 4.f;
    std::vector<QuickCmd>   quick;
    std::vector<CatalogMod> mods;
    CatalogBench            bench;
};

// ---- Biçim denetimi (Actions botu scripts/lib/manifest.mjs ile aynı kurallar) ----
bool catalog_valid_id(const std::string& id);    // [a-z0-9-], 3-64, baş/son '-' yok
bool catalog_valid_file(const std::string& f);   // [A-Za-z0-9._+-], 1-128, ".jar" ile biter, ".." yok
bool catalog_valid_mc(const std::string& mc);    // [0-9a-z.-], 1-32
bool catalog_valid_name(const std::string& n);   // 1-40 bayt, kontrol karakteri yok
bool catalog_safe_url(const CatalogMod& m, std::string& err);  // https://cdn.modrinth.com/data/<proje>/versions/<sürüm>/<dosya>
bool catalog_valid_hex(const std::string& s, std::size_t len);

bool catalog_parse_index(const std::string& body, CatalogIndex& out, std::string& err);
bool catalog_parse_pack(const std::string& body, CatalogPack& out, std::string& err);  // tüm kuralları uygular
std::string catalog_pack_json(const CatalogPack& p);  // kararlı alan sırası (bot da aynı biçimi yazar)

// ---- Ağ (testlerde sahte) ----
struct CatalogNet {
    std::function<HttpResult(const std::string& url)> get;
    std::function<bool(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err)> download;
};
std::string catalog_raw_url(const std::string& path);  // raw.githubusercontent.com
std::string catalog_cdn_url(const std::string& path);  // cdn.jsdelivr.net yedeği
// Önce raw, olmazsa jsDelivr; ikisi de olmazsa cacheFile. Başarılı yanıt cacheFile'a yazılır.
bool catalog_fetch_index(const CatalogNet& net, const fs::path& cacheFile, CatalogIndex& out, bool& fromCache, std::string& err);
// Manifest indirilir, boyutu ve SHA-256'sı index kaydıyla karşılaştırılır, sonra ayrıştırılır.
bool catalog_fetch_pack(const CatalogNet& net, const CatalogEntry& e, CatalogPack& out, std::string& raw, std::string& err);

// ---- Filtre (bellekte, ağ yok) ----
struct CatalogFilter {
    std::string query, tag, mc;  // boş: hepsi
    int         sort = 0;        // 0 en yeni, 1 en yüksek FPS, 2 en az mod
};
std::vector<std::size_t> catalog_filter(const CatalogIndex& idx, const CatalogFilter& f);
std::vector<std::string> catalog_mc_list(const CatalogIndex& idx);  // yeniden eskiye

// ---- Gönderim kodu (Issue formuna giden kısa metin; bot tam manifesti Modrinth'ten üretir) ----
std::string catalog_submit_code(const CatalogPack& p);
std::string catalog_issue_url(const CatalogPack& p, const std::string& code, bool& fits);  // fits=false: kod panoya

// ---- v7.7 "Senin GPU'nda kaç FPS?" ----
// Ekran kartı adını sürücüden bağımsız anahtara çevirir (PPL-Catalog scripts/lib/fps.mjs gpuKey ile birebir aynı kural):
// "NVIDIA GeForce RTX 3060/PCIe/SSE2" -> "geforce rtx 3060", "Mesa Intel(R) UHD Graphics 620 (KBL GT2)" -> "uhd graphics 620".
std::string catalog_gpu_key(const std::string& gpu);
bool        catalog_gpu_software(const std::string& key);  // llvmpipe/softpipe/swiftshader: ölçüm paylaşılmaz

struct FpsMine {  // bu bilgisayarda bir katalog paketiyle alınmış son ölçüm
    std::string packId;
    double      avg = 0, low1 = 0;
};
struct FpsEstimate {
    enum Kind { None, Own, Same, Scaled } kind = None;
    double avg = 0, low1 = 0;
    int    n = 0;  // Same: ölçüm sayısı, Scaled: karşılaştırmada kullanılan ortak paket ölçümü sayısı
};
// Own: bu pakette kendi ölçümün. Same: aynı ekran kartında topluluk medyanı. Scaled: başka kartların bu paketteki
// ölçümü x (senin kartın / o kart) oranı; oran ikinizin de ölçüldüğü diğer paketlerden (medyan). Veri yoksa None.
FpsEstimate catalog_fps_estimate(const CatalogIndex& idx, const CatalogEntry& e, const std::string& myKey, const std::vector<FpsMine>& mine);

// Ölçüm paylaşımı: PPLFPS1 kodu ve PPL-Catalog "fps" Issue formu adresi (sunucu yok; bot kodu okur).
std::string catalog_fps_code(const std::string& packId, const std::string& manifestSha256, const std::string& gpu, const std::string& mc,
                             double avg, double low1, double seconds);
std::string catalog_fps_issue_url(const std::string& packName, const std::string& code);

// ---- Kurulum (catalog_install.cpp) ----
// Jar'lar <modsDir>/.ppl_dl/ altına iner (en çok 4 paralel), boyut + SHA-1 + SHA-512 + SHA-256 doğrulanınca
// <modsDir>/ içine taşınır. Aynı özetli dosya zaten varsa indirilmez. Bir dosya bile tutmazsa false (taşınan kalır).
struct CatalogInstallOut {
    int                      downloaded = 0, reused = 0;
    std::vector<std::string> sha256s;  // approvedMods'a eklenecek
};
bool catalog_download_mods(const CatalogNet& net, const CatalogPack& p, const fs::path& modsDir, Job* job, CatalogInstallOut& out,
                           std::string& err);
// Güncelleme: eski manifestte olup yenisinde olmayan jar'lar <modsDir>/.ppl_old/ altına taşınır.
int catalog_retire_old(const CatalogPack& oldPack, const CatalogPack& newPack, const fs::path& modsDir);

// Yeni kategori (arayüz iş parçacığında): ad paket adı (çakışırsa " (2)"), ayarlar manifestten. Boş: 32 sınırı.
std::string catalog_make_category(Config& c, const CatalogPack& p, const std::string& manifestSha256);
fs::path    catalog_saved_manifest(const Config& c, const std::string& categoryId);  // <kategori>/catalog.pplpack.json

} // namespace hl

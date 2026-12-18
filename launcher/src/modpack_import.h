// modpack_import.h — v7.4 Modpack içe aktarma ve başka launcher'dan taşıma.
//
// Kaynaklar (hepsi yeni bir PPL kategorisine dönüşür; kategori kendi oyun + mod klasörünü kullanır):
//   .mrpack            Modrinth modpack (modrinth.index.json + overrides/ + client-overrides/). Prism, Modrinth App,
//                      ATLauncher ve PPL'in kendi dışa aktarımı bu biçimdedir.
//   CurseForge .zip    manifest.json (manifestType minecraftModpack) + overrides/. Dosyalar projectID/fileID ile
//                      gelir: CurseForge API anahtarı varsa (launcher.json cfApiKey ya da derlemeye gömülü) ad, adres ve
//                      SHA-1 API'den alınır; yoksa curseforge.com'un herkese açık indirme yönlendirmesi kullanılır ve
//                      dosyanın türü içeriğinden anlaşılır (mod / kaynak paketi / shader). Özetsiz jar'lar OYNA'daki
//                      Modrinth + VirusTotal denetiminden geçer (v3.2), yani güvenlik kapısı atlanmaz.
//   Prism dışa aktarımı  instance.cfg + mmc-pack.json içeren .zip.
//   Instance taşıma    Prism Launcher, CurseForge uygulaması, Modrinth App ve resmi launcher klasörleri (diske dokunmadan
//                      okunur, dosyalar kopyalanır; kaynak instance değişmez).
// Ağ ve disk işi yalnızca kullanıcı "İçe aktar"a basınca, Job içinde. Oyun sürecine girmez (0 FPS etkisi).
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "job.h"
#include "net.h"
#include "platform.h"

namespace hl {

class ZipReader;

struct ImportFile {
    std::string path;                 // oyun klasörüne göre hedef ("mods/x.jar"); CF'de çözümlenene kadar boş olabilir
    std::vector<std::string> urls;    // denenecek adresler (ilk başarılı olan)
    std::string sha1, sha512;         // boşsa doğrulanmaz (yalnızca CF anahtarsız yol)
    long long   size = 0;
    bool        optional = false;     // mrpack env.client "optional"
    long long   cfProject = 0, cfFile = 0;
};

struct ImportPlan {
    std::string kind;     // mrpack | curseforge | prism | prism-zip | curseforge-app | modrinth-app | official
    std::string name, packVersion;
    std::string mc, loader = "vanilla", loaderVer;  // loader: fabric | quilt | forge | neoforge | vanilla
    std::vector<ImportFile> files;
    std::string overridesDir = "overrides";  // zip içindeki önek (CF: manifest.overrides)
    std::string zipRoot;                     // prism-zip: ".minecraft/" önekinin önündeki klasör ("Ad/" ya da "")
    fs::path    sourceDir;                   // instance taşıma: kaynak oyun klasörü
    std::vector<std::string> warnings;
};

// ---- Saf ayrıştırıcılar (ağ/disk yok; testler) ----
bool import_parse_mrpack(const std::string& indexJson, ImportPlan& out, std::string& err);
bool import_parse_cf_manifest(const std::string& manifestJson, ImportPlan& out, std::string& err);
// "forge-47.2.0" / "neoforge-21.1.77" / "fabric-0.16.10" / "quilt-0.26.0" -> yükleyici + sürüm
bool import_parse_loader_id(const std::string& id, std::string& loader, std::string& ver);
// Resmi/Prism sürüm kimliği: "fabric-loader-0.16.10-1.21.4", "1.20.1-forge-47.2.0", "neoforge-21.1.77",
// "quilt-loader-0.26-1.20.1", "1.21.4" -> mc + yükleyici (+ sürüm). NeoForge'da mc sürüm numarasından çıkarılır.
void import_parse_version_id(const std::string& id, std::string& mc, std::string& loader, std::string& ver);
// mrpack indirme adresi kuralı (Modrinth biçim belgesi): https + cdn.modrinth.com, github.com,
// raw.githubusercontent.com, gitlab.com.
bool import_mrpack_url_ok(const std::string& url);
// Prism: instance.cfg (name=...) + mmc-pack.json (components: net.minecraft, net.fabricmc.fabric-loader, ...)
bool import_parse_prism(const std::string& instanceCfg, const std::string& mmcPack, ImportPlan& out, std::string& err);
// CurseForge uygulaması: minecraftinstance.json (gameVersion, baseModLoader.name "forge-47.2.0")
bool import_parse_cf_instance(const std::string& json, ImportPlan& out, std::string& err);
// NeoForge sürümünden Minecraft sürümü: "21.1.77" -> "1.21.1", "20.4.237" -> "1.20.4", "21.0.10-beta" -> "1.21",
// "26.1.0.5" -> "26.1".
std::string neoforge_mc_of(const std::string& nfVersion);

// Zip içeriğinden tür: mrpack, curseforge ya da prism-zip. Diğerleri: false + err.
bool import_inspect_zip(const ZipReader& z, ImportPlan& out, std::string& err);
bool import_inspect_file(const fs::path& file, ImportPlan& out, std::string& err);

// İndirilen CF dosyasının türü (zip içeriğinden): "mods" | "resourcepacks" | "shaderpacks" | "" (bilinmiyor -> mods)
std::string import_sniff_folder(const ZipReader& z);

// ---- Başka launcher'lar (diskte bulunan instance'lar) ----
struct ImportSource {
    std::string kind, name, mc, loader, loaderVer;
    fs::path    dir;       // instance klasörü (içinde oyun klasörü)
    fs::path    gameDir;   // mods/, config/, saves/ ... burada
};
// Yollar ortamdan (APPDATA, HOME, XDG_DATA_HOME, USERPROFILE) ve mcDir'den. env testte sahte verilebilir.
std::vector<ImportSource> import_find_sources(const fs::path& mcDir, HostOs os, std::string (*env)(const char*));
// launcher_profiles.json (resmi launcher): özel gameDir'li ya da sürümü modlu profiller.
std::vector<ImportSource> import_parse_official(const std::string& profilesJson, const fs::path& mcDir);
bool import_plan_from_source(const ImportSource& s, ImportPlan& out, std::string& err);

// ---- Çalıştırma ----
struct ImportNet {
    std::function<bool(const std::string& url, const fs::path& dst, const std::string& sha1, std::string& err)> download;
    std::function<HttpResult(const std::string& url, const std::string& body, const std::vector<std::string>& headers)> post;
    std::string cfApiKey;  // boşsa anahtarsız yol
};
struct ImportOptions {
    bool copySaves = true;      // instance taşıma: dünyalar da kopyalansın
    bool includeOptional = true;
};
struct ImportResult {
    int downloaded = 0, copied = 0, overrides = 0;
    std::vector<std::string> sha256s;  // indirilen ve özeti doğrulanan jar'lar (approvedMods'a eklenir)
    std::vector<std::string> manual;   // indirilemeyen dosyalar (ad + sayfa adresi): kullanıcı elle indirir
};
// CF dosyalarını API ile ya da yönlendirmeyle çözer (yalnızca curseforge türünde gerekir).
bool import_resolve_cf(const ImportNet& net, ImportPlan& p, std::string& err);
// modsDir: kategorinin mod bırakma klasörü, gameDir: oyun klasörü. zipFile: mrpack/CF/prism-zip için kaynak.
bool import_run(const ImportNet& net, const ImportPlan& p, const fs::path& zipFile, const fs::path& modsDir, const fs::path& gameDir,
                const ImportOptions& o, Job* job, ImportResult& r, std::string& err);

// Arayüzün kullandığı gömülü anahtar (derleme: -DPPL_CF_API_KEY=...), yoksa "".
const char* cf_builtin_key();

} // namespace hl

// mrpack.h — v4.0 ".mrpack Dışa Aktar": etkin kategoriyi Modrinth modpack dosyası olarak yazar. Zalith Launcher ve
// PojavLauncher (Android) bu dosyayı tek dokunuşla içe aktarır; masaüstünde Prism/Modrinth App de açar.
//   modrinth.index.json  formatVersion 1, game minecraft, dependencies {minecraft, fabric-loader | quilt-loader}
//   files[]              Modrinth'te kayıtlı jar'lar (SHA-512 eşleşmesi): indirme adresi + sha1/sha512 + boyut
//   overrides/           Modrinth'te olmayan jar'lar (HybridEngine evrensel jar dahil), config/, options.txt,
//                        servers.dat, hybridengine/*.properties (HUD, kısa komutlar, analiz)
// Sıkıştırmasız (stored) zip: jar'lar zaten sıkıştırılmış, kod küçük kalır. Ağ yalnızca Modrinth sorgusu içindir;
// sorgu başarısız olursa tüm jar'lar overrides/ içine konur (paket yine çalışır, yalnızca büyür).
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "job.h"
#include "launch.h"
#include "platform.h"

namespace hl {

// ---- Zip yazıcı (stored, UTF-8 adlar, Zip64 yok) ----
struct ZipEntry {
    std::string name;   // "/" ayraçlı göreli ad
    fs::path    file;   // boşsa data kullanılır
    std::string data;
};
bool zip_write(const fs::path& out, const std::vector<ZipEntry>& entries, std::string& err);
std::uint32_t crc32_update(std::uint32_t crc, const void* data, std::size_t len);

// ---- Sürüm profili: <mcDir>/versions/<id>/<id>.json içinden Minecraft ve yükleyici sürümü ----
struct PackVersion {
    std::string mc, loaderKey, loaderVer;  // loaderKey: "fabric-loader" | "quilt-loader" | "" (vanilla)
};
bool pack_version_info(const fs::path& mcDir, const std::string& versionId, PackVersion& out, std::string& err);

struct PackFile {
    std::string path, sha1, sha512, url;
    long long   size = 0;
};
std::string mrpack_index_json(const std::string& name, const std::string& versionId, const PackVersion& v,
                              const std::vector<PackFile>& files);

// Modrinth version_files yanıtından sha512 -> PackFile (yalnızca cdn.modrinth.com adresleri kabul edilir).
bool mrpack_parse_known(const std::string& resp, const std::string& path, const std::string& sha512, PackFile& out);

// Ağ (testlerde sahte): JSON gövdeyi POST eder, yanıt gövdesini döndürür; başarısızsa false.
using PackPost = std::function<bool(const std::string& url, const std::string& body, std::string& resp)>;

struct PackResult {
    fs::path    out;
    int         remote = 0, local = 0, overrides = 0;
    std::string err;
};
// Etkin kategoriyi dışa aktarır: <mcDir>/photonpulse/exports/<kategori>-<tarih>.mrpack
// userDir: kategorinin mod bırakma klasörü (category_mods_dir); oyun profilinin mods/ klasörüyle birleştirilir.
bool mrpack_export(const Config& c, const fs::path& userDir, const PackPost& post, Job& j, PackResult& r);
std::string mrpack_safe_name(const std::string& name);  // dosya adı için: harf/rakam/-/_ , boşsa "kategori"

} // namespace hl

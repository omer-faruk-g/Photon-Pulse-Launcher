// versions.h — Minecraft sürümleri: Mojang sürüm listesi, Fabric/Quilt/saf (vanilla) profil, kütüphaneler, yerel (natives)
// kütüphaneler, ses/doku dosyaları ve gereken Java çalışma ortamının indirilmesi. Yalnızca launcher'da, OYNA öncesi bir Job
// içinde. v7.2: Mojang listesindeki TÜM sürümler (en eski alfadan 26.x'e); HybridEngine yalnız engine_supports() sürümlerinde.
#pragma once
#include <string>
#include <vector>

#include "job.h"
#include "json.h"
#include "platform.h"

namespace hl {

constexpr const char* kHomeMc = "1.21.7";  // kurulum profilinin sürümü (TLauncher "sj")
constexpr const char* kMinMc  = "1.21.4";  // Arkadaşlara "Katıl" için en eski sürüm (v7.2'den beri sürüm listesini sınırlamaz)
constexpr const char* kMinFabricMc = "1.14";  // Fabric (ve Quilt) bundan eski kararlı sürümlerde yok: saf (vanilla) kurulur

struct McVersion {
    std::string id, url, sha1;
    std::string type = "release";  // release | snapshot | old_beta | old_alpha (Mojang listesindeki gibi)
};

// "1.21.10" > "1.21.7", "26.1" > "1.21.10". Sayısal olmayan parçalar 0 sayılır.
int  version_cmp(const std::string& a, const std::string& b);
// v7.2: Mojang listesindeki tüm sürümler (kararlı, snapshot, beta, alfa; kHomeMc hariç: kurulum profili), en yeniden eskiye.
bool versions_fetch(std::vector<McVersion>& out, std::string& err);
void versions_from_manifest(const Json& manifest, std::vector<McVersion>& out);  // ağsız çekirdek (test edilir)
bool mc_is_release(const McVersion& v);
// Seçicide gösterilecek sürümler: kararlılar her zaman, snapshot ve beta/alfa isteğe bağlı; arama metni kimlikte geçmeli.
std::vector<const McVersion*> versions_filter(const std::vector<McVersion>& all, bool snapshots, bool old,
                                              const std::string& query, bool oldestFirst);
// Fabric/Quilt bu sürüm için var olabilir mi (ön kestirim; kesin karar meta sunucusunda). Beta/alfa ve 1.14 öncesi: hayır.
bool fabric_possible(const std::string& mc, const std::string& type);
// launcher.json / kategori değeri: "quilt" | "vanilla" | (diğer her şey) "fabric".
std::string normalize_loader(const std::string& loader);

// Launcher'ın kurduğu profilin kimliği ve klasör adı: "ppl-fabric-1.21.10", "ppl-vanilla-1.8.9" (sabit).
std::string profile_id(const std::string& loader, const std::string& mc);

// Sürümü kurar ya da eksiklerini tamamlar (var olan dosyalar boyutla atlanır). job.cancel ile durdurulabilir.
// loader: "fabric" | "quilt" | "vanilla". gameDir verilirse 1.6 öncesi sürümlerin ses dosyaları <gameDir>/resources'a da
// kopyalanır. Eski (1.19 öncesi) sürümlerin yerel kütüphane arşivleri indirilir; açılmaları natives_extract (natives.h) ile.
bool version_install(const fs::path& mcDir, const std::string& mc, const std::string& loader, Job& job, std::string& err,
                     const fs::path& gameDir = {});

// Eski biçim yerel kütüphane: lib["natives"][işletim sistemi] sınıflandırıcısı ("natives-windows", ${arch} -> 64). Yoksa "".
std::string native_classifier(const Json& lib, HostOs os);
// Asset dizini sanal mı (1.7.2 öncesi "legacy" ya da "pre-1.6"): dosyalar assets/virtual/<id>/<ad> altına kopyalanır.
bool assets_virtual(const Json& assetIndex);
// Sürüm JSON'u eski LWJGL 2 kullanıyor mu (1.12.2 ve öncesi): macOS'ta -XstartOnFirstThread verilmemeli.
bool uses_lwjgl2(const Json& versionJson);

// Sürüm JSON'undaki javaVersion.component için Mojang Java çalışma ortamı yolu (javaw/java); yoksa "".
std::string runtime_java(const fs::path& mcDir, const std::string& component);

// v7.0: Mojang runtime listesindeki platform anahtarı: windows-x64 | linux | mac-os-arm64 | mac-os.
const char* mojang_runtime_platform(HostOs os, const std::string& arch);
// Adoptium yedek yolu: bileşen -> Java ana sürümü (bilinmiyorsa 0) ve API adresi (Windows / bilinmeyen mimari: "").
int         adoptium_feature(const std::string& component);
std::string adoptium_api_url(int feature, HostOs os, const std::string& arch);

} // namespace hl

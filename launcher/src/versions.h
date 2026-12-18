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
// Fabric/Quilt bu sürüm için var olabilir mi (ön kestirim; kesin karar meta sunucusunda). Beta/alfa: hayır.
// v7.2: 1.14 öncesinde yalnızca Legacy Fabric'in sürümleri (legacy_fabric_version): "fabric" yükleyicisi onlarda
// Legacy Fabric kurar (meta.legacyfabric.net). Quilt 1.14 öncesinde yok.
bool fabric_possible(const std::string& mc, const std::string& type);
bool quilt_possible(const std::string& mc, const std::string& type);
// Legacy Fabric'in (ve HybridEngine Lite'ın) desteklediği 1.14 öncesi sürümler (meta.legacyfabric.net kararlı listesi,
// 36 sürüm): 1.3.1 - 1.8.9 arasının çoğu, 1.9.4, 1.10.2, 1.11.2, 1.12.2, 1.13.2.
bool legacy_fabric_version(const std::string& mc);
// Fabric yükleyicisinin meta adresi (sonunda /): 1.14+ meta.fabricmc.net, Legacy Fabric sürümleri meta.legacyfabric.net,
// Quilt meta.quiltmc.org. Kütüphanelerde url yoksa kullanılacak Maven: loader_default_maven.
std::string loader_meta_url(const std::string& loader, const std::string& mc);
std::string loader_default_maven(const std::string& loader, const std::string& mc);
// Modrinth "loaders" filtresi (bağımlılık indirme): fabric -> ["fabric"], Legacy Fabric -> ["legacy-fabric"],
// quilt -> ["quilt","fabric"].
std::string modrinth_loaders(const std::string& loader, const std::string& mc);
// launcher.json / kategori değeri: "quilt" | "vanilla" | (diğer her şey) "fabric".
std::string normalize_loader(const std::string& loader);  // v7.4: + "forge" | "neoforge"
bool        loader_is_forge(const std::string& loader);       // forge | neoforge (HybridEngine yok, mod taraması yok)
bool forge_possible(const std::string& mc, const std::string& type);     // v7.4: 1.12.2+ kararlı (yeni kurucu)
bool neoforge_possible(const std::string& mc, const std::string& type);  // v7.4: 1.20.2+ kararlı (26.x dahil)
// v7.4: Forge/NeoForge kurucusu (loader_forge.cpp kendini kaydeder; testler onu bağlamazsa kurulum hata verir).
using ForgeInstallFn = bool (*)(const fs::path& mcDir, const std::string& mc, const std::string& loader, const std::string& ver,
                                const std::string& javaComponent, Job& job, std::string& err);
void set_forge_installer(ForgeInstallFn fn);

// --------------------
// v7.2: HybridEngine katmanı (mod tarafı: com.hybridengine.core.Adapters ile aynı kural).
//   Full: kendi adaptörü olan sürümler (1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4): tüm çizim özellikleri.
//   Lite: diğer Fabric sürümleri (1.14+, 26.x) ve Legacy Fabric sürümleri (1.3.2-1.13.2): motor, HUD, kısa komut, analiz.
//   None: Fabric/Legacy Fabric olmayan sürümler (1.0-1.2.5, ara sürümler, beta/alfa, haftalık snapshot'lar).
enum class EngineTier { None, Lite, Full };
EngineTier engine_tier(const std::string& mc);
bool engine_supports(const std::string& mc);  // tier != None
bool engine_full(const std::string& mc);      // tier == Full
// HybridEngine'li profilin en düşük Java'sı 21'dir (mod Java 21 ile derlenir). Sürümün istediği bileşen daha eskiyse
// (1.16.5 ve öncesi jre-legacy = 8, 1.17 alpha = 16, 1.18-1.20.4 gamma = 17) java-runtime-delta (21) döner.
std::string engine_java_component(const std::string& mc, const std::string& loader, const std::string& component);

// Launcher'ın kurduğu profilin kimliği ve klasör adı: "ppl-fabric-1.21.10", "ppl-vanilla-1.8.9" (sabit).
std::string profile_id(const std::string& loader, const std::string& mc);

// Sürümü kurar ya da eksiklerini tamamlar (var olan dosyalar boyutla atlanır). job.cancel ile durdurulabilir.
// loader: "fabric" | "quilt" | "vanilla". gameDir verilirse 1.6 öncesi sürümlerin ses dosyaları <gameDir>/resources'a da
// kopyalanır. Eski (1.19 öncesi) sürümlerin yerel kütüphane arşivleri indirilir; açılmaları natives_extract (natives.h) ile.
// v7.4: loader "forge" | "neoforge" resmi kurucuyu çalıştırır (loader_forge.h); loaderVer boşsa önerilen sürüm.
bool version_install(const fs::path& mcDir, const std::string& mc, const std::string& loader, Job& job, std::string& err,
                     const fs::path& gameDir = {}, const std::string& loaderVer = "");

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

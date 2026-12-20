// launch.h — launcher.json ayarları ve sürüm JSON'undan (versions/<id>/<id>.json) oyun komutunun kurulması.
#pragma once
#include <string>
#include <vector>

#include "category.h"
#include "platform.h"

namespace hl {

// Marka: pencere başlığı, Oyna sekmesi başlığı ve oyuna giden ${launcher_name}/${launcher_version}.
inline constexpr const char* kLauncherName    = "Photon Pulse Launcher (PPL)";
inline constexpr const char* kLauncherVersion = "v7.8.0";

struct Config {
    std::string mcDir;            // .minecraft kökü (libraries, assets, versions)
    std::string versionId = "sj";
    std::string homeGameDir;      // kurulum profilinin oyun klasörü (TLauncher sj: versions/sj); launcher.json "gameDir"
    std::string gameDir;          // etkin kategorinin oyun klasörü (legacy kategoride homeGameDir); kaydedilmez
    std::string java;             // java(w) yolu; boşsa runtime klasörü / PATH
    std::string username = "Player";
    std::string skinModel = "classic";  // classic | slim
    int         xmxMb = 4096;
    int         gameWidth = 1280;   // oyun penceresi: --width / --height
    int         gameHeight = 720;
    bool        benchSkyOnly = false;  // Ultra benchmark: mod benchmark.skyOnly (render.properties), varsayılan kapalı
    // v3: seçili sürüm. selMc boşsa kurulum profili (versionId/gameDir, HybridEngine 1.21.7) açılır; doluysa launcher'ın
    // kurduğu profil: versions/ppl-<loader>-<selMc> (HybridEngine'siz).
    std::string selMc;
    std::string selLoader = "fabric";  // fabric | quilt | vanilla (v7.2: saf) | forge | neoforge (v7.4, HybridEngine'siz)
    std::string selLoaderVer;          // v7.4: Forge/NeoForge sürümü (boş: önerilen); kategoriyle saklanır
    bool        autoVersion = true;    // mod klasöründeki modlara göre sürümü otomatik seç
    std::string msClientId;            // Microsoft girişi için Azure uygulama kimliği; v7.4: boşsa PPL'in gömülü kimliği
    std::string cfApiKey;              // v7.4 CurseForge API anahtarı (isteğe bağlı; boşsa gömülü ya da herkese açık yol)
    std::string language = "tr";       // arayüz dili (Google çeviri önbelleği: <gameDir>/hybridengine/language/<dil>.bin)
    // v3.2 VirusTotal köprüsü: Modrinth'te doğrulanmamış mod için soru. "Hayır" yanıtı false olarak kaydedilir.
    bool        askVirusTotal = true;
    std::vector<std::string> approvedMods;  // "Modu Onayla" denen jar'ların SHA-256'ları (küçük harf)
    // v3.3 PvP HUD (yalnızca HybridEngine profili). OYNA'da hybridengine.properties'e hud.* olarak yazılır; kapalı modülün
    // mixin'i oyunda hiç uygulanmaz, sınıfı yüklenmez. FPS varsayılan açık (v3.2'deki sade "FPS: N" satırı).
    bool        hudFps = true, hudCps = false, hudPing = false, hudZoom = false;
    std::string zoomKey = "C";   // A-Z, 0-9, F1-F12, LEFT_ALT, LEFT_CONTROL, MOUSE4, MOUSE5 ...
    float       zoomFactor = 4.f;  // 1.5x - 50x (oyunda tekerlekle değişir)
    // v3.3 çökme doktoru: launcher oyun açıkken kapandıysa sonraki açılışta da rapor aranır.
    long long   lastGameStart = 0;  // Unix saniyesi
    std::string lastGameDir;
    std::string lastCrashSeen;      // gösterilmiş son çökme raporu (dosya adı)
    // v3.4 arkadaş sunucusu (https://...; boşsa arkadaş istekleri/davetleri kapalı, LAN paylaşımı yine çalışır).
    std::string friendHub;
    // v7.8 PPL Röle (internet dünya paylaşımı, relay/): https://... Boş bırakılırsa varsayılan röle kullanılır.
    std::string relayUrl;
    // v3.5 Görünüm stüdyosu
    std::string capeId;          // "" yok | "ppl:<anahtar>" (PPL pelerini; yalnızca HybridEngine modunda görünür)
    std::string mineskinKey;     // v6.2: yalnızca eski launcher.json'dan okunur; açılışta şifreli accounts.bin'e taşınır
    bool        srBridge = true; // SkinsRestorer sunucularında imzalı skin otomatik uygulansın (mod: /skin url)
    bool        lookPublish = true;  // görünüm arkadaş sunucusunda yayınlansın (PPL oyuncuları birbirini görsün)
    // v3.6 arayüz: vurgu rengi ve oyun başlayınca launcher'ı simge durumuna küçültme.
    std::string accent = "aurora";  // v6.3: aurora (varsayılan, zümrüt -> camgöbeği) | sage | photon | emerald | ruby | violet
    bool        minimizeOnPlay = true;
    // v5.1/v6.3 görsel kimlik: tema, hareketi azalt, karşılama sihirbazı tamamlandı mı ve eski kullanıcılara bir kez
    // gösterilen "yeni görünüm" şeridi. v5.1'in açık "daylight" teması v6.3'te kaldırıldı (Karbon'a taşınır).
    std::string theme = "carbon";   // v6.3: carbon (Pro Client, varsayılan) | obsidian (Sakin Gece)
    bool        reduceMotion = false;
    bool        onboarded = false;      // launcher.json yoksa (ilk açılış) false: sihirbaz açılır
    bool        themeHintSeen = true;   // v6.3 öncesi launcher.json: false (yeni görünüm şeridi bir kez görünür)
    // v4.0 kategoriler (category.h). Aşağıdaki çalışma alanları etkin kategorinin kopyasıdır.
    std::vector<Category>  categories;
    std::string            activeCategory;
    std::vector<FavServer> servers;
    bool                   analysis = false;  // [ ] Mod FPS Analizi
    std::vector<QuickCmd>  quick;              // tek tuşlu sunucu komutları
    bool                   catLegacy = true;   // etkin kategori v3 klasörlerini kullanıyor
    std::string            modsDir;            // etkin kategorinin mod bırakma klasörü (boş: <mcDir>/photonpulse/mods)
    // v5.0 grafik arka ucu (gfx_select.h): auto | vulkan | opengl, tüm kategoriler için tek ayar.
    std::string graphicsBackend = "auto";
    // v7.4 genişletilmiş HUD (tüm kategoriler için ortak): açık modüller ve oyun içi düzenleyici tuşu (sağ Shift).
    std::vector<std::string> hudExtra;  // coords, dir, clock, day, speed, mem, armor, potions, keys
    std::string hudEditKey = "RIGHT_SHIFT";
    bool        hudBackend = true;  // HUD'da "Backend: Vulkan / OpenGL" satırı
    bool        hudWatermark = true;  // 7.6 oyun içi sol altta küçük "PPL" filigranı (hybridengine.properties hud.watermark)
    bool        autoUpdate = true;  // v6.5 otomatik güncelleme (updater.h); launcher.json "autoUpdate": false kapatır
    bool        fairPlay = false;   // v6.3 PPL Fair-Play: LAN'a açılan dünyada adil oyun kilidi (varsayılan kapalı)
    // v7.1 Yerleşik Grafik Motoru (1.21.7-1.21.8 + Sodium): auto | hybridvk | opengl. hybridengine.properties gfx.engine.
    std::string gfxEngine = "auto";
    bool        gpuHigh = true;        // çift GPU'lu dizüstü: oyun yüksek performanslı GPU'da (Windows tercih / Linux PRIME)
    bool        zgc = false;           // Generational ZGC (düşük duraklama; RAM'i bol sistemler için), kapalıysa G1
    bool        perfAdaptive = false, perfBattery = true, perfVrr = false;  // mod donanım bekçisi (perf.*)
    std::string gfxVulkanBad;   // Vulkan'ın açılışta çöktüğü sürücünün anahtarı (Otomatik bu sürücüde OpenGL kullanır)
    std::vector<std::string> gfxDisabled;  // PPL'in grafik seçimi için kenara aldığı jar'lar (Sodium/Iris/VulkanMod)
    // v7.3 Müzik Merkezi (music.h). Müzik launcher sürecinde çalar; oyuna yalnızca HUD satırı gider.
    int         musicVolume = 60;          // 0-100
    std::string musicStation;              // son çalınan istasyon kimliği (boş: yok)
    std::string musicFolder;               // yerel müzik klasörü (UTF-8)
    std::string musicGameMusic = "duck";   // PPL müziği çalarken oyun müziği: mute | duck (%25) | keep
    std::string musicHud = "toast";        // oyun içi "Şu an çalıyor": off | toast (şarkı değişince 4 sn) | pinned
    std::string musicHudCorner = "tr";     // tl | tr | bl | br
    bool        musicKeys = true;          // oyunda Ctrl + ok tuşları
    std::string spotifyClientId;           // v7.6 Spotify Connect: kullanıcının kendi Spotify uygulama kimliği (32 hex)
    // v7.4 Discord durum gösterimi (discord_rpc.h): varsayılan açık; Discord kapalıysa hiçbir şey olmaz.
    bool        discordRpc = true;
    std::string discordAppId;              // boşsa derlemeye gömülü PPL kimliği
};

// v5.1 karşılama sihirbazı: fiziksel belleğe göre önerilen -Xmx (MB). Bilinmiyorsa (0) 4096.
int suggested_xmx_mb(long long totalMb);

// zoomKey için kabul edilen adlar (mod tarafı HudConfig.keyCode ile aynı).
bool valid_zoom_key(const std::string& k);
// v7.4: genişletilmiş HUD modül kimlikleri (mod/core HudLayout.TEXT + GRAPHIC ile aynı sıra).
extern const char* const kHudExtraIds[9];
bool hud_extra_valid(const std::string& id);

// Oyunun açılacağı profil: sürüm JSON'u kimliği ve oyun klasörü.
struct LaunchTarget {
    std::string versionId;
    std::string gameDir;
    bool        home = true;  // kurulum profili (HybridEngine)
};
LaunchTarget active_target(const Config& c);

// Oturum bilgisi: çevrimdışı hesaplarda userType "legacy", Microsoft'ta "msa".
struct Auth {
    std::string name, uuid, token, userType = "legacy", xuid, clientId;
};
Auth offline_auth(const std::string& name);

struct Json;
bool        rules_allow(const Json& rules);           // Mojang kütüphane/argüman kuralları
// v7.2: "grup:ad:sürüm[:sınıf]" -> "grup:ad[:sınıf]". Yükleyici profili (Legacy Fabric LWJGL...) aynı anahtarlı
// vanilla kütüphanesinin yerine geçer; iki sürüm birden sınıf yoluna / natives klasörüne girmez.
std::string lib_key(const std::string& name);
std::string maven_path(const std::string& name);      // "grup:ad:sürüm[:sınıf]" -> göreli jar yolu

fs::path config_path();  // <exe klasörü>/launcher.json (macOS: data_dir()/launcher.json)
// v7.0: Mojang kural adı ("windows" | "osx" | "linux") ve mimariye uymayan yerel kütüphane paketleri.
const char* mojang_os_name(HostOs os);
bool        native_lib_skipped(const std::string& libName, HostOs os, const std::string& arch);
bool     config_load(Config& c, std::string& err);  // dosya yoksa varsayılanlar + false
bool     config_save(const Config& c);
bool     valid_username(const std::string& n);  // 3-16, [A-Za-z0-9_]

std::string offline_uuid(const std::string& name);  // UUID v3("OfflinePlayer:" + ad), tiresiz

// argv[0] = java. Eksik kütüphaneler 'warn'a eklenir (başlatmayı engellemez). inheritsFrom'lu profiller (Fabric/Quilt)
// üst sürümle birleştirilir.
bool build_command(const Config& c, const LaunchTarget& t, const Auth& auth, std::vector<std::string>& argv,
                   std::string& err, std::string& warn);

} // namespace hl

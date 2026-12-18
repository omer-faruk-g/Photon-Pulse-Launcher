// category.h — v4.0 Akıllı Kategoriler (PvP, Survival, SMP ve özel kategoriler).
// Her kategori kendi sürümünü, RAM'ini, HUD kutucuklarını, mod analizi seçimini, favori sunucusunu ve kısa komut
// tuşlarını saklar. Config'deki "çalışma" alanları (selMc, xmxMb, hud*, ...) her zaman etkin kategorinin kopyasıdır:
// sayfalar yalnızca cfg'yi değiştirir, config_save yazmadan önce bu alanları etkin kategoriye geri toplar.
// Klasörler: eski kurulum (v3) "legacy" kategoride kalır (versions/sj + photonpulse/mods). Yeni kategoriler kendi
// oyun ve mod klasörünü kullanır: <mcDir>/photonpulse/categories/<id>/{game,mods}. Oyunda ek iş yoktur (0 FPS).
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace hl {
namespace fs = std::filesystem;
struct Config;
struct Json;

struct QuickCmd {
    std::string key;  // valid_zoom_key ile aynı ad listesi (A-Z, 0-9, F1-F12, MOUSE4 ...)
    std::string cmd;  // "/" ile başlar
};

struct FavServer {
    std::string name, addr;  // addr: host veya host:port
    std::string category;    // boşsa etkin kategoride açılır
};

struct Category {
    std::string id, name;
    bool        legacy = false;  // v3 kurulum klasörleri (ilk göçte PvP)
    std::string selMc, selLoader = "fabric";
    std::string loaderVer;  // v7.4: Forge/NeoForge sürümü (boş: önerilen) — içe aktarılan pakette paketin sürümü
    bool        autoVersion = true;
    int         xmxMb = 4096;
    bool        hudFps = true, hudCps = false, hudPing = false, hudZoom = false;
    std::string zoomKey = "C";
    float       zoomFactor = 4.f;
    bool        analysis = false;  // [ ] Mod FPS Analizi
    std::vector<QuickCmd> quick;
    // v4.1 Katalog Pazarı: kategori bir katalog paketinden kurulduysa
    std::string catalogId, catalogSha256;  // paket kimliği ve kurulan manifestin SHA-256'sı (güncelleme denetimi)
    bool        catalogPending = false;    // kurulum yarıda kaldı: "Kurulumu tamamla / Sil" sorulur
};

constexpr int kMaxCategories = 32;
constexpr int kMaxQuick = 9;
constexpr int kMaxServers = 24;

bool valid_category_name(const std::string& n);  // 1-24 bayt, kontrol karakteri yok, baş/son boşluk yok
bool valid_quick_cmd(const std::string& c);      // "/" + 1-100 yazdırılabilir karakter, satır sonu yok
bool valid_server_addr(const std::string& a);    // host[:port], port 1-65535, boşluk yok

// launcher.json okuma/yazma (config_load / config_save çağırır).
void        categories_read(const Json& j, Config& c);
std::string categories_json(const Config& c);  // "  \"categories\": [...],\n  \"activeCategory\": ..., servers" satırları

void category_migrate(Config& c);   // liste boşsa: PvP (legacy, mevcut ayarlar), Survival, SMP
void category_capture(Config& c);   // çalışma alanları -> etkin kategori
bool category_apply(Config& c, const std::string& id, bool capture = true);  // capture: önce, sonra kategori -> çalışma alanları + klasörler
const Category* category_active(const Config& c);
Category*       category_find(Config& c, const std::string& id);

std::string category_add(Config& c, const std::string& name);  // yeni id; ayarlar etkin kategoriden kopyalanır
bool        category_rename(Config& c, const std::string& id, const std::string& name);
bool        category_remove(Config& c, const std::string& id);  // son kategori silinmez; klasörler diskte kalır
bool        category_move(Config& c, const std::string& id, int delta);

fs::path category_root(const Config& c, const std::string& id);  // <mcDir>/photonpulse/categories/<id>
// Yeni kategorinin oyun klasörünü hazırlar: options.txt ve servers.dat kaynak klasörden kopyalanır (yoksa).
void category_seed_game_dir(const fs::path& from, const fs::path& to);

} // namespace hl

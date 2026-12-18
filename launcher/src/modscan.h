// modscan.h — mod klasörü tarayıcısı. Kullanıcının bıraktığı jar'ları (<mcDir>/photonpulse/mods) okur: yükleyici
// (Fabric/Quilt; Forge/NeoForge tanınır ama desteklenmez), Minecraft sürüm aralığı ve bağımlılıklar. Hepsine uyan en yeni
// sürümü seçer, eksik bağımlılıkları Modrinth'ten indirir (SHA-1 doğrulamalı) ve uyumlu jar'ları profilin mods klasörüne
// eşitler. Hiçbir mod yeniden derlenmez. Yalnızca launcher'da, OYNA öncesi Job içinde ve Modlar sayfasında çalışır.
#pragma once
#include <string>
#include <vector>

#include "job.h"
#include "platform.h"

namespace hl {

struct ModDep {
    std::string id;
    std::vector<std::string> ranges;  // herhangi biri tutarsa uyar (boş = her sürüm)
};

struct ModInfo {
    std::string file;     // jar dosya adı
    std::string id, name, version;
    std::string loader;   // fabric | quilt | forge | neoforge | ?
    std::vector<ModDep> deps;
    std::vector<std::string> provides;  // id + provides + gömülü jar'ların id'leri
    std::string scanErr;  // jar okunurken bulunan sorun (sürümden bağımsız)
    std::string problem;  // boşsa uyumlu (scanErr + seçili sürüm/yükleyici/bağımlılık kontrolü)
};

struct ModPlan {
    std::vector<ModInfo> mods;           // kullanıcı modları (sorunlu olanlar dahil)
    std::string mc;                      // seçilen Minecraft sürümü ("1.21.7" = kurulum profili olabilir)
    std::string loader = "fabric";
    std::vector<std::string> notes;      // kullanıcıya gösterilecek açıklamalar
    std::vector<std::string> profileIds; // profilin kendi modlarının sağladığı id'ler (bağımlılık sayılır, kopyalanmaz)
};

// Profilin mods klasöründeki (ppl-user-* hariç) jar'ların sağladığı id'ler.
std::vector<std::string> profile_mod_ids(const fs::path& profileMods);

// Profile kopyalanan kullanıcı jar'ı: "ppl-user-<dosya>"; listesi mods/.ppl_synced. İki modpack kilidi
// (launcher modpack.cpp, mod ModpackLock.java) yalnızca bu listede ve bu önekle olan jar'ları fazla saymaz.
constexpr const char* kUserPrefix = "ppl-user-";
constexpr const char* kSyncedList = ".ppl_synced";

bool open_folder(const fs::path& dir);  // Windows: Gezgin, Linux: xdg-open, macOS: Finder (open)
bool reveal_file(const fs::path& file);  // Windows: Gezgin'de dosya seçili açılır, Linux: klasörü açar

fs::path user_mods_dir(const fs::path& mcDir);  // <mcDir>/photonpulse/mods (yoksa oluşturulur)

// Fabric sürüm koşulu: ">=1.21 <1.22", "~1.21.3", "^1.21", "1.21.x", "*", "1.21.7". Her parça VE ile bağlanır.
bool version_matches(const std::string& range, const std::string& version);

std::vector<ModInfo> scan_mods(const fs::path& dir);  // dizindeki tüm .jar'lar (alt klasörler hariç)

// candidates: en yeniden eskiye. Seçili sürüm (preferMc; boşsa kHomeMc) tüm modlara uyuyorsa korunur; yoksa hepsine
// uyan en yeni sürüm, o da yoksa en çok moda uyan en yeni sürüm.
// Uymayan modların problem alanı doldurulur.
ModPlan plan_mods(std::vector<ModInfo> mods, const std::vector<std::string>& candidates, const std::string& preferMc,
                  const std::string& preferLoader, bool autoVersion);

// Seçili mc/loader/profileIds için problem alanlarını yeniden hesaplar. Dönüş: indirilebilecek eksik bağımlılık id'leri.
std::vector<std::string> evaluate_mods(ModPlan& plan);
// v7.2: HybridEngine'in bu yükleyici/sürümde kullandığı olay API'sinin mod id'si: "fabric-api" (1.14+),
// "legacy-fabric-api" (Legacy Fabric 1.6.4 - 1.12.2) ya da "" (saf ya da API'siz Legacy sürümü).
std::string engine_event_api(const std::string& loader, const std::string& mc);
// id'yi Modrinth'ten plan.mc/plan.loader için dir'e indirir (SHA-1/SHA-512 denetimli; aynı dosya varsa indirmez).
bool download_dep(const std::string& id, const ModPlan& plan, const fs::path& dir, Job& job, std::string& err);

// Eksik bağımlılıkları Modrinth'ten kullanıcı mod klasörüne indirir (en çok 3 tur; indirilenler de taranır).
bool resolve_deps(const fs::path& userDir, ModPlan& plan, Job& job, std::string& err);

// Uyumlu kullanıcı modlarını profilin mods klasörüne "ppl-user-" önekiyle kopyalar; önceki eşitlemeden kalan ve artık
// seçilmeyenleri siler (yalnızca kendi kopyaladıklarını; liste: mods/.ppl_synced). Profilde aynı id'li mod varsa atlanır.
bool sync_mods(const fs::path& userDir, const fs::path& profileMods, ModPlan& plan, std::string& err);

} // namespace hl

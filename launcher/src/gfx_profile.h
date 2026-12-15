// gfx_profile.h — v6.3 donanım profili: gfx yoklaması (GPU adı, yazılım çizici), çekirdek sayısı ve RAM'den bir
// başlangıç önerisi çıkarır. Yalnızca ÖNERİ'dir: kullanıcı "Uygula"ya basmadıkça hiçbir ayar değişmez. Saf fonksiyon,
// tests/gfx_profile_test.cpp ile sınanır. Kademe sınırları kaba sezgiseldir; ölçüm (F9) her zaman son sözü söyler.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace hl {

enum class GfxTier { Low = 0, Balanced, High, Ultra };

struct GfxProfileIn {
    bool        probeOk = false;   // Vulkan yoklaması başarılı
    bool        software = false;  // llvmpipe / SwiftShader / Microsoft Basic Render
    std::string device;            // yoklamadaki GPU adı ("" = bilinmiyor)
    unsigned    cores = 0;         // mantıksal çekirdek
    long long   ramMb = 0;         // toplam RAM
    bool        macos = false;     // v7.0: macOS (OpenGL en fazla 4.1 Core, Vulkan yalnızca MoltenVK ile)
};

struct GfxProfile {
    GfxTier tier = GfxTier::Balanced;
    bool    integrated = false;  // tümleşik / mobil GPU tahmini
    std::string reason;          // kullanıcıya kısa gerekçe (Türkçe kaynak, T() ile çevrilir)
    int viewDistance = 12;       // öneri metni için (options.txt'e yazılmaz)
    // Uygula'da yazılacak anahtarlar: render.properties ve hybridengine.properties.
    std::vector<std::pair<std::string, std::string>> render, engine;
};

bool        gfx_is_integrated(const std::string& device);
bool        gfx_is_software(const std::string& device);
GfxProfile  gfx_profile_pick(const GfxProfileIn& in);
const char* gfx_tier_name(GfxTier t);  // "Düşük" | "Dengeli" | "Yüksek" | "Ultra" (T() kaynağı)

} // namespace hl

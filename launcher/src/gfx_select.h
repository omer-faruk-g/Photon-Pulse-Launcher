// gfx_select.h — v5.0 grafik arka ucu seçimi (launcher tarafı). Tercih (Otomatik / Vulkan / OpenGL), Minecraft sürümü
// ve sürücü yoklaması (gfx_probe.h) birleşir: 26.4+ için oyunun "Graphics API" ayarı options.txt'e yazılır, 1.21.4 ve
// 1.21.11 için Vulkan = VulkanMod. Saf fonksiyonlar (dosya işleri hariç) test edilebilir: tests/gfx_select_test.cpp.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

enum class GfxPref { Auto, Vulkan, OpenGL };
GfxPref     gfx_pref_parse(const std::string& s);  // "auto" | "vulkan" | "opengl"; bilinmeyen -> Auto
const char* gfx_pref_str(GfxPref p);

// Launcher'ın alt süreçte yaptığı Vulkan yoklamasının özeti (native probe_json çıktısı).
struct GfxProbe {
    int         status = -1;  // -1 yapılmadı, 0 tamam, >0 native ProbeStatus, 100 alt süreç çöktü/zaman aşımı
    bool        software = false;
    std::string device, driver, api, driverInfo;
    bool        hybridOk = false;  // v7.1 hibrit Vulkan arazi ön koşulları (Vulkan 1.2 + GL paylaşımı için dış bellek)
    std::string hybridText;
    std::string key() const;  // sürücü değişince değişen anahtar (cihaz | sürücü | sürücü bilgisi)
    bool        ok() const { return status == 0; }
};
bool        gfx_probe_parse(const std::string& json, GfxProbe& out);
std::string gfx_probe_summary(const GfxProbe& p);  // "NVIDIA GeForce RTX 3060 (NVIDIA, Vulkan 1.3.280)" ya da neden

// Oyunun hangi çiziciyle açılacağı.
enum class GfxRoute { OpenGL, Vulkan, VulkanMod };
const char* gfx_route_name(GfxRoute r);  // "OpenGL" | "Vulkan" | "Vulkan (VulkanMod)"

struct GfxPlan {
    GfxRoute    route = GfxRoute::OpenGL;
    bool        writeOptions = false;  // 26.4+: options.txt'teki grafik API ayarı yazılsın
    bool        vulkanModNeeded = false;
    std::string note;  // kullanıcıya tek satırlık bilgi ("" = yok); T() ile çevrilir
};

// Sürüm sınıfları: 26.4+ yerleşik Vulkan, VulkanMod'u olan 1.21.x sürümleri.
bool gfx_builtin_vulkan(const std::string& mc);
bool gfx_vulkanmod_available(const std::string& mc);  // 1.21.4 ve 1.21.11 (Modrinth'te 1.21.8 için yapı yok)

// home: kurulum profili (HybridEngine 1.21.7, her zaman OpenGL). vulkanBad: bu sürücüde Vulkan daha önce açılışta
// çöktü. hasVulkanMod: kullanıcının mod klasöründe VulkanMod var.
GfxPlan gfx_plan(GfxPref pref, const std::string& mc, bool home, const GfxProbe& probe, bool vulkanBad, bool hasVulkanMod);

// 26.4 options.txt: grafik API anahtarı ve değerleri (Minecraft'ın kendi ayar dosyası; diğer satırlara dokunulmaz).
extern const char* const kGfxOptionKey;
const char* gfx_option_value(GfxRoute r);
// key:value satırını değiştirir ya da ekler. Dosya yoksa oluşturur. Değişiklik yoksa yazmaz (changed=false).
bool options_set(const fs::path& file, const std::string& key, const std::string& value, bool& changed, std::string& err);

// Mod klasöründeki VulkanMod / Sodium / Iris jar adları (fabric.mod.json kimliğine göre).
std::vector<std::string> gfx_find_mods(const fs::path& modsDir, const char* modId);

} // namespace hl

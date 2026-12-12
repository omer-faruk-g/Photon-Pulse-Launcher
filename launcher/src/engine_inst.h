// engine_inst.h — v4.0 evrensel HybridEngine jar'ının kategorilere kurulması.
// Jar GitHub'da yayınlanmaz: kişi kaynaktan derler (tools/build_mod.ps1), derleme çıktısı
// <mcDir>/photonpulse/engine/ klasörüne kopyalanır. Launcher legacy olmayan kategorinin mod klasörüne bu jar'ı koyar;
// jar'ın fabric.mod.json "minecraft" koşulu desteklenen sürümleri listelediği için otomatik sürüm seçimi de buna uyar.
#pragma once
#include <string>

#include "platform.h"

namespace hl {

struct Config;

// HybridEngine 4.0 adaptörlerinin desteklediği Minecraft sürümleri (mod tarafı: com.hybridengine.core.McAdapters).
bool engine_supports(const std::string& mc);
const char* engine_supported_text();  // "1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4"

// Vulkan varsayılan çizici olan sürümler (26.4+): ham OpenGL çizim özellikleri yalnızca OpenGL seçiliyse çalışır.
bool engine_vulkan_default(const std::string& mc);

fs::path engine_dir(const Config& c);    // <mcDir>/photonpulse/engine (yoksa oluşturulur)
fs::path engine_jar_find(const Config& c);  // en yeni hybridengine*.jar; yoksa boş

struct EngineSync {
    bool        installed = false;  // kategori mod klasöründe güncel jar var
    bool        copied = false;     // bu çağrıda kopyalandı
    std::string sha256;             // kopyalanan jar (VirusTotal sorusundan muaf tutulur)
    std::string err;
};
// Legacy olmayan kategoride engine jar'ını mod klasörüne eşitler; eski hybridengine*.jar kopyalarını siler.
EngineSync engine_sync(const Config& c, const fs::path& modsDir);

// Ortak görünüm dosyaları (skin.png, skin_model.txt, look.properties, capes/) kurulum klasöründen kategori
// klasörüne kopyalanır (mod bunları kendi oyun klasöründen okur). Yalnızca değişenler yazılır.
void engine_share_look(const fs::path& homeGameDir, const fs::path& gameDir);

} // namespace hl

// engine_inst.h — v4.0 evrensel HybridEngine jar'ının kategorilere kurulması.
// Jar GitHub'da yayınlanmaz: kişi kaynaktan derler (tools/build_mod.ps1), derleme çıktısı
// <mcDir>/photonpulse/engine/ klasörüne kopyalanır. Launcher legacy olmayan kategorinin mod klasörüne bu jar'ı koyar;
// jar'ın fabric.mod.json "minecraft" koşulu desteklenen sürümleri listelediği için otomatik sürüm seçimi de buna uyar.
#pragma once
#include <string>

#include "platform.h"
#include "versions.h"

namespace hl {

struct Config;

// HybridEngine katmanı (engine_tier, engine_supports, engine_full, engine_java_component): versions.h.
const char* engine_supported_text();  // tam adaptörlü sürümler: "1.21.4, 1.21.7-1.21.8, 1.21.11, 26.4"

// Vulkan varsayılan çizici olan sürümler (26.4+): ham OpenGL çizim özellikleri yalnızca OpenGL seçiliyse çalışır.
bool engine_vulkan_default(const std::string& mc);

fs::path engine_dir(const Config& c);    // <mcDir>/photonpulse/engine (yoksa oluşturulur)
fs::path engine_jar_find(const Config& c);  // en yeni hybridengine*.jar; yoksa boş
bool     is_engine_jar_file(const fs::path& p);  // v7.4: dışa açıldı (Forge eşitlemesi HybridEngine jarını atlar)

struct EngineSync {
    bool        installed = false;  // kategori mod klasöründe güncel jar var
    bool        copied = false;     // bu çağrıda kopyalandı
    std::string sha256;             // kopyalanan jar (VirusTotal sorusundan muaf tutulur)
    std::string err;
};
// Legacy olmayan kategoride engine jar'ını mod klasörüne eşitler; eski hybridengine*.jar kopyalarını siler.
// v7.2: profile=true ile kategori türüne bakılmaz: legacy (PvP) kategoride kurulum profili DIŞINDAKİ bir sürümün kendi
// profil mods klasörüne (versions/ppl-fabric-<sürüm>/mods) jar konur; kurulum profiline modpack kilidi bakar, dokunulmaz.
EngineSync engine_sync(const Config& c, const fs::path& modsDir, bool profile = false);

// Ortak görünüm dosyaları (skin.png, skin_model.txt, look.properties, capes/) kurulum klasöründen kategori
// klasörüne kopyalanır (mod bunları kendi oyun klasöründen okur). Yalnızca değişenler yazılır.
void engine_share_look(const fs::path& homeGameDir, const fs::path& gameDir);

} // namespace hl

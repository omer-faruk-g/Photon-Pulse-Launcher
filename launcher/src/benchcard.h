// benchcard.h — v4.0 Mod FPS Analizi sonuçları ve paylaşılabilir benchmark kartı (.png).
// Mod (HybridEngine) iki dosya yazar, ikisi de yalnızca "[ ] Mod FPS Analizi" tikliyken ya da kart tuşuna basılınca:
//   <oyun>/hybridengine/analysis/last.json  — son oturumun mod başına kare süresi payı (render thread örneklemesi)
//   <oyun>/hybridengine/bench/<zaman>.json — benchmark özeti (GPU, sürüm, ortalama/zirve/%1 düşük FPS, ilk modlar)
// Launcher kartı kendi yazılımsal vektör çizicisiyle (yumuşak kenarlı şekiller + stb_truetype metin) çizer ve
// <oyun>/screenshots/ppl-bench-<zaman>.png olarak kaydeder. GPU/GL gerekmez: oyun açıkken de güvenle çalışır.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct ModCost {
    std::string id, name;
    double      ms = 0;     // kare başına tahmini süre
    double      share = 0;  // render thread örneklerindeki payı (0..1)
};

// v5.1: saniye başına kare süresi (mod FrameClock serisi, analysis/last.json "frametimes").
struct FramePoint {
    float avg = 0, worst = 0;  // ms
};

struct BenchResult {
    std::string time;      // "2026-12-12 10:41"
    std::string mc, gpu, cpu, renderer, category, player, loader;
    std::string backendDetail;  // v5.0: "VulkanMod", "Zink", Vulkan sürücüsü ("NVIDIA") ya da ""
    double      avgFps = 0, peakFps = 0, low1Fps = 0, frameMs = 0, seconds = 0;
    long long   samples = 0;  // analiz örnek sayısı (0: analiz kapalıydı)
    std::vector<ModCost> mods;  // en çok süre alandan aza
    std::vector<FramePoint> frametimes;  // v5.1, eskiden yeniye, en çok 1800 (30 dakika)
    // v7.1: mod PipelineInfo alanları ("Hibrit Vulkan (arazi)" / "OpenGL (Sodium)" / "Native Vulkan").
    std::string pipeline;
    double      culledPct = -1;  // GPU/CPU ayıklama oranı (yoksa -1)
    double      gainPct = 0;     // önceki OpenGL ölçümüne göre ortalama FPS farkı (bench_compare doldurur)
    bool        hasGain = false;
};

// Mod dosyalarını okur (bench/*.json ve analysis/last.json aynı alan adlarını kullanır). Eksik alan boş kalır.
bool bench_parse(const std::string& json, BenchResult& out, std::string& err);

// Kart: 1200x630 PNG, seçili vurgu rengiyle (photon | emerald | ruby | violet). Emoji yok, yalnızca vektör şekiller.
// v7.1: r OpenGL dışı bir hattaysa, aynı MC sürümündeki en yeni önceki OpenGL ölçümüne (benchJson'dan eski dosyalar)
// göre FPS kazancını r.gainPct/hasGain'e yazar. Karşılaştırılacak ölçüm yoksa false.
bool bench_compare(const fs::path& gameDir, const fs::path& benchJson, BenchResult& r);
bool bench_is_opengl(const std::string& pipeline);

bool bench_card_png(const BenchResult& r, const std::string& accent, const fs::path& out, std::string& err);

// Bu bilgisayarın işlemci adı (Windows kayıt defteri / Linux /proc/cpuinfo); bulunamazsa "".
std::string cpu_name();

// <gameDir>/hybridengine/bench içindeki, adı `after`dan büyük (daha yeni) json dosyaları, eskiden yeniye.
std::vector<fs::path> bench_new_files(const fs::path& gameDir, const std::string& after);

// Kart dosyasının yolu: <gameDir>/screenshots/ppl-bench-<json adı>.png
fs::path bench_card_path(const fs::path& gameDir, const fs::path& benchJson);

} // namespace hl

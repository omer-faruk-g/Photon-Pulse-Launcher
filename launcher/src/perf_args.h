// perf_args.h — v7.1 oyun başlatma performans argümanları: VkPipelineCache klasörü, iş parçacığı sınırları.
#pragma once
#include <string>
#include <vector>

#include "launch.h"

namespace hl {

// Çekirdek sayısına göre arka plan iş parçacığı sınırı: Minecraft'ın worker havuzu (max.bg.threads) render thread'ine
// ve Sodium derleyicilerine yer bıraksın. cores<=0: bilinmiyor.
int perf_bg_threads(int cores);
// -Dhybridengine.vkcache=<veri>/vk_shader_cache, -Dmax.bg.threads=N, GC iş parçacığı sınırları.
std::vector<std::string> perf_jvm_args(const Config& c, int cores = -1);
// Çift GPU: Windows'ta java(w) için DirectX "yüksek performans" tercihi (HKCU, yönetici gerekmez); Linux'ta oyun
// sürecine PRIME ortam değişkenleri. Dönüş: kullanıcıya tek satır bilgi ("" = bir şey yapılmadı).
std::string perf_apply_gpu_preference(const Config& c, const std::string& javaPath);

} // namespace hl

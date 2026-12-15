// cache.h — v7.1 VkPipelineCache disk önbelleği (vk_shader_cache klasörü).
// Dosya: "PPLVKPC1" | u32 biçim=1 | u32 0 | u64 yük boyu | SHA-256(yük) | yük (sürücünün VkPipelineCache verisi).
// Okurken: boyut sınırı, özet, Vulkan önbellek başlığı (headerSize >= 32, version 1, vendor/device/UUID eşleşmesi)
// denetlenir; tutmazsa dosya silinir ve boş önbellekle başlanır. Bozuk ya da başka sürücüye ait veri sürücüye
// hiç verilmez. Yazma geçici dosya + yeniden adlandırma; klasörde en fazla 3 önbellek tutulur (en yeniler).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hybrid::vkt {

constexpr std::size_t kCacheMaxBytes = 64U * 1024U * 1024U;
constexpr int kCacheKeep = 3;

struct CacheKey {
    std::uint32_t vendor = 0, device = 0, driverVersion = 0, engineVersion = 0;
    std::uint8_t uuid[16] = {};  // VkPhysicalDeviceProperties::pipelineCacheUUID
};

enum CacheStatus : int {
    kCacheOk = 0,
    kCacheMissing = 1,   // dosya yok (ilk açılış ya da sürücü değişti)
    kCacheTooBig = 2,
    kCacheBadHeader = 3, // bizim başlığımız ya da Vulkan başlığı tutmuyor
    kCacheBadHash = 4,
    kCacheOtherDevice = 5,
    kCacheIoError = 6,
};
const char* cache_status_text(int s);

std::string cache_file_name(const CacheKey& k);  // "pc-<vendor>-<device>-<driver>-<uuid8>-e<engine>.bin"

// Ham dosya içeriğini doğrular; tamamsa yükü out'a kopyalar.
int cache_parse(const std::uint8_t* file, std::size_t n, const CacheKey& k, std::vector<std::uint8_t>& out);
// Yükü dosya biçimine sarar.
std::vector<std::uint8_t> cache_wrap(const std::uint8_t* payload, std::size_t n);

// dir: UTF-8 klasör yolu (yoksa oluşturulur). load başarısızsa (eksik dışında) bozuk dosyayı siler.
int cache_load(const char* dir, const CacheKey& k, std::vector<std::uint8_t>& out);
int cache_store(const char* dir, const CacheKey& k, const std::uint8_t* payload, std::size_t n);

} // namespace hybrid::vkt

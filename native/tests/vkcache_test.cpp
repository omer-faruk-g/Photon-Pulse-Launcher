// vkcache_test — v7.1 VkPipelineCache disk önbelleği: gidiş-dönüş, bozuk/yabancı/kesik/büyük dosyalar sürücüye
// hiç verilmez ve silinir, en fazla 3 dosya tutulur, UTF-8 klasör adı.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "vkt/cache.h"

using namespace hybrid::vkt;
namespace fs = std::filesystem;

static int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c);    \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

// Sürücünün döndürdüğü veriyi taklit eder: VkPipelineCacheHeaderVersionOne + gövde.
static std::vector<std::uint8_t> fake_payload(const CacheKey& k, std::size_t body) {
    std::vector<std::uint8_t> p(32 + body);
    const std::uint32_t h[4] = {32, 1, k.vendor, k.device};
    std::memcpy(p.data(), h, 16);
    std::memcpy(p.data() + 16, k.uuid, 16);
    for (std::size_t i = 0; i < body; ++i) p[32 + i] = static_cast<std::uint8_t>(i * 7);
    return p;
}

static std::vector<std::uint8_t> slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void spit(const fs::path& p, const std::vector<std::uint8_t>& d) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
}

int main() {
    // u8path: Windows'ta dar dize ANSI kod sayfasıyla çevrilir (ğ kaybolur); oyun yolu da Java'dan UTF-8 gelir.
    const fs::path dir = fs::temp_directory_path() / fs::u8path("ppl-vkcache-test-\xC3\xB6\xC4\x9F\xC3\xBC");
    std::error_code ec;
    fs::remove_all(dir, ec);
    const std::string dirU8 = reinterpret_cast<const char*>(dir.u8string().c_str());
    CacheKey k;
    k.vendor = 0x10DE, k.device = 0x2484, k.driverVersion = 0x7654321, k.engineVersion = 71;
    for (int i = 0; i < 16; ++i) k.uuid[i] = static_cast<std::uint8_t>(i * 13 + 1);
    const auto payload = fake_payload(k, 5000);
    const fs::path file = dir / cache_file_name(k);

    std::printf("[1] ilk acilis: dosya yok\n");
    std::vector<std::uint8_t> out;
    CHECK(cache_load(dirU8.c_str(), k, out) == kCacheMissing && out.empty());
    std::printf("[2] yaz + oku\n");
    CHECK(cache_store(dirU8.c_str(), k, payload.data(), payload.size()) == kCacheOk);
    CHECK(fs::exists(file));
    CHECK(cache_load(dirU8.c_str(), k, out) == kCacheOk && out == payload);

    std::printf("[3] bozuk ozet -> silinir\n");
    auto raw = slurp(file);
    if (raw.size() < 64) raw.resize(64);  // [2] başarısızsa çökme yerine HATA
    raw[raw.size() - 10] ^= 0x55;
    spit(file, raw);
    out.clear();
    CHECK(cache_load(dirU8.c_str(), k, out) == kCacheBadHash && out.empty());
    CHECK(!fs::exists(file));

    std::printf("[4] baska surucu/UUID -> reddedilir\n");
    {
        CacheKey other = k;
        other.uuid[3] ^= 1;
        const auto wrapped = cache_wrap(fake_payload(other, 100).data(), 132);
        std::vector<std::uint8_t> o;
        CHECK(cache_parse(wrapped.data(), wrapped.size(), k, o) == kCacheOtherDevice && o.empty());
        other = k;
        other.vendor = 0x1002;
        const auto w2 = cache_wrap(fake_payload(other, 100).data(), 132);
        CHECK(cache_parse(w2.data(), w2.size(), k, o) == kCacheOtherDevice);
    }
    std::printf("[5] kesik/sahte basliklar\n");
    {
        auto w = cache_wrap(payload.data(), payload.size());
        std::vector<std::uint8_t> o;
        for (std::size_t n : {std::size_t(0), std::size_t(7), std::size_t(30), std::size_t(64), w.size() - 1})
            CHECK(cache_parse(w.data(), n, k, o) != kCacheOk);
        auto bad = w;
        bad[0] = 'X';
        CHECK(cache_parse(bad.data(), bad.size(), k, o) == kCacheBadHeader);
        // Vulkan başlığı headerSize 16 (geçersiz) ama özet doğru
        auto p2 = payload;
        p2[0] = 16;
        auto w2 = cache_wrap(p2.data(), p2.size());
        CHECK(cache_parse(w2.data(), w2.size(), k, o) == kCacheBadHeader);
        // yük boyu alanı dosyadan büyük
        auto w3 = w;
        w3[16] = 0xFF, w3[17] = 0xFF, w3[18] = 0xFF;
        CHECK(cache_parse(w3.data(), w3.size(), k, o) != kCacheOk);
        // 64 MB üstü
        auto w4 = w;
        const std::uint64_t huge = kCacheMaxBytes + 1;
        std::memcpy(w4.data() + 16, &huge, 8);
        CHECK(cache_parse(w4.data(), w4.size(), k, o) == kCacheTooBig);
        CHECK(o.empty());
    }
    std::printf("[6] en fazla %d dosya tutulur\n", kCacheKeep);
    {
        for (int i = 0; i < 6; ++i) {
            CacheKey ki = k;
            ki.driverVersion = 1000 + i;
            const auto pi = fake_payload(ki, 64);
            CHECK(cache_store(dirU8.c_str(), ki, pi.data(), pi.size()) == kCacheOk);
        }
        int n = 0;
        for (auto& e : fs::directory_iterator(dir)) n += e.path().extension() == ".bin";
        if (n != kCacheKeep) for (auto& e : fs::directory_iterator(dir)) std::printf("    %s\n", e.path().filename().string().c_str());
        CHECK(n == kCacheKeep);
        for (auto& e : fs::directory_iterator(dir)) CHECK(e.path().extension() != ".tmp");
    }
    fs::remove_all(dir, ec);
    std::printf(g_fail ? "vkcache_test: %d HATA\n" : "vkcache_test: OK\n", g_fail);
    return g_fail ? 1 : 0;
}

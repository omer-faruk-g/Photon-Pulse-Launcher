// ring_test.cpp — SPSC halkanın iki thread arasında doğruluğu + verimi (Minecraft'sız).
// Üretici a = 0,1,2,... sırasıyla yazar; tüketici her kaydın tam olarak beklenen sıra numarası olduğunu doğrular
// (kayıp, tekrar ya da yarım yazılmış kayıt = hata).
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

#include "../src/ring.h"

namespace {
constexpr std::uint32_t kCap = 1024;
constexpr std::uint32_t kCount = 20'000'000;
alignas(64) std::uint8_t g_buf[hybrid::kRingData + kCap * sizeof(hybrid::RingRecord)];
}  // namespace

int main() {
    hybrid::SpscRing ring(g_buf, sizeof(g_buf));
    if (!ring.valid() || ring.capacity() != kCap) {
        std::printf("[ring_test] gecersiz halka\n");
        return 1;
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::thread producer([&ring] {
        for (std::uint32_t i = 0; i < kCount;) {
            const hybrid::RingRecord r{static_cast<std::int32_t>(i & 15), static_cast<std::int32_t>(i),
                                       static_cast<double>(i) * 0.5};
            if (ring.push(r)) ++i;  // dolu: tekrar dene (testte meşgul bekleme kabul)
        }
    });

    std::uint32_t expected = 0, errors = 0;
    while (expected < kCount) {
        ring.drain([&](const hybrid::RingRecord& r) {
            const bool ok = r.a == static_cast<std::int32_t>(expected) &&
                            r.type == static_cast<std::int32_t>(expected & 15) &&
                            r.value == static_cast<double>(expected) * 0.5;
            errors += ok ? 0 : 1;
            ++expected;
        });
    }
    producer.join();
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();

    std::printf("[ring_test] %u kayit, hata=%u, %.2f ns/kayit\n", kCount, errors, ns / kCount);
    // v6.2 negatif test: Java tarafı head'i bozuk yazarsa tüketici en çok kapasite kadar kayıt okur.
    {
        alignas(64) static std::uint8_t bad[hybrid::kRingData + 64 * sizeof(hybrid::RingRecord)] = {};
        hybrid::SpscRing r2(bad, sizeof(bad));
        *reinterpret_cast<std::uint32_t*>(bad + hybrid::kRingHead) = 0xFFFFFFF0u;  // tail 0, head ~4 milyar
        std::uint32_t seen = 0;
        const std::uint32_t n = r2.drain([&seen](const hybrid::RingRecord&) { ++seen; });
        if (n > r2.capacity() || seen > r2.capacity()) ++errors;
        std::printf("[ring_test] bozuk head: %u kayit okundu (sinir %u)\n", seen, r2.capacity());
    }
    std::printf("[ring_test] %s\n", errors == 0 ? "OK" : "BASARISIZ");
    return errors == 0 ? 0 : 1;
}

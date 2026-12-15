// cull_test.cpp — SIMD culling (AVX2 ya da ARM64 NEON) doğruluk + hız testi (Minecraft'sız).
// 1) RD 32 ızgarası (65x65x24 section) + gerçekçi kamera frustumları: SIMD == skaler.
// 2) Rastgele kutular + rastgele düzlemler: sınır dışı farklar FMA yuvarlamasından mı, kontrol.
// 3) ns/section benchmark.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#ifdef _WIN32
#include <malloc.h>
#else
// Linux: aligned_alloc (boyut hizanın katı olmalı; v6.4: maske boyutu 64'ün katı olmayabilir, yukarı yuvarlanır).
static void* _aligned_malloc(std::size_t n, std::size_t a) { return std::aligned_alloc(a, (n + a - 1) / a * a); }
static void _aligned_free(void* p) { std::free(p); }
#endif

#include "../src/cull.h"
#include "../src/cull_mt.h"

using namespace hybrid;

namespace {

constexpr std::uint32_t kRd    = 32;
constexpr std::uint32_t kSide  = kRd * 2 + 1;
constexpr std::uint32_t kCount = kSide * kSide * 24;  // 101.400 section
constexpr std::uint32_t kStride = (kCount + 15) & ~15u;  // her eksen dizisi 64 bayt katı

struct Boxes {
    float* axis[kAxisCount];
};

Boxes alloc_boxes() {
    Boxes b{};
    for (auto& a : b.axis) {
        a = static_cast<float*>(_aligned_malloc(kStride * sizeof(float), 64));
        std::memset(a, 0, kStride * sizeof(float));
    }
    return b;
}

void fill_grid(Boxes& b) {
    std::uint32_t i = 0;
    for (std::uint32_t x = 0; x < kSide; ++x)
        for (std::uint32_t z = 0; z < kSide; ++z)
            for (std::uint32_t y = 0; y < 24; ++y, ++i) {
                const float bx = (static_cast<float>(x) - kRd) * 16.0f;
                const float by = static_cast<float>(y) * 16.0f - 64.0f;
                const float bz = (static_cast<float>(z) - kRd) * 16.0f;
                b.axis[kMinX][i] = bx;  b.axis[kMaxX][i] = bx + 16.0f;
                b.axis[kMinY][i] = by;  b.axis[kMaxY][i] = by + 16.0f;
                b.axis[kMinZ][i] = bz;  b.axis[kMaxZ][i] = bz + 16.0f;
            }
}

void set_plane(Frustum& f, int p, float nx, float ny, float nz, float d) {
    f.nx[p] = nx; f.ny[p] = ny; f.nz[p] = nz; f.d[p] = d;
}

// Kamera: konum, yaw/pitch (radyan), dikey FOV 70°, en-boy 16:9, uzak düzlem 512.
Frustum camera_frustum(float cx, float cy, float cz, float yaw, float pitch) {
    const float fx = std::cos(pitch) * std::sin(yaw), fy = std::sin(pitch), fz = std::cos(pitch) * std::cos(yaw);
    const float rx = std::cos(yaw), ry = 0.0f, rz = -std::sin(yaw);
    const float ux = fy * rz - fz * ry, uy = fz * rx - fx * rz, uz = fx * ry - fy * rx;  // f x r
    const float hy = 35.0f * 3.14159265f / 180.0f;
    const float hx = std::atan(std::tan(hy) * 16.0f / 9.0f);

    Frustum f{};
    auto plane = [&](int p, float nx, float ny, float nz) {
        set_plane(f, p, nx, ny, nz, -(nx * cx + ny * cy + nz * cz));
    };
    const float sx = std::sin(hx), cxh = std::cos(hx), sy = std::sin(hy), cyh = std::cos(hy);
    plane(0, sx * fx + cxh * rx, sx * fy + cxh * ry, sx * fz + cxh * rz);   // sol
    plane(1, sx * fx - cxh * rx, sx * fy - cxh * ry, sx * fz - cxh * rz);   // sağ
    plane(2, sy * fx + cyh * ux, sy * fy + cyh * uy, sy * fz + cyh * uz);   // alt
    plane(3, sy * fx - cyh * ux, sy * fy - cyh * uy, sy * fz - cyh * uz);   // üst
    set_plane(f, 4, fx, fy, fz, -(fx * cx + fy * cy + fz * cz) - 0.05f);    // yakın
    set_plane(f, 5, -fx, -fy, -fz, (fx * cx + fy * cy + fz * cz) + 512.0f);  // uzak
    for (int p = 6; p < 8; ++p) set_plane(f, p, 0, 0, 0, 1);  // dolgu: her zaman içeride
    return f;
}

// Kutu i için en küçük p-vertex uzaklığı (double): sıfıra çok yakınsa fark yuvarlamadandır.
double min_dist(const Frustum& f, const Boxes& b, std::uint32_t i) {
    double m = 1e300;
    for (int p = 0; p < 6; ++p) {
        const double x = f.nx[p] >= 0 ? b.axis[kMaxX][i] : b.axis[kMinX][i];
        const double y = f.ny[p] >= 0 ? b.axis[kMaxY][i] : b.axis[kMinY][i];
        const double z = f.nz[p] >= 0 ? b.axis[kMaxZ][i] : b.axis[kMinZ][i];
        const double dist = f.nx[p] * x + f.ny[p] * y + f.nz[p] * z + f.d[p];
        if (std::fabs(dist) < m) m = std::fabs(dist);
    }
    return m;
}

// Maskeleri karşılaştırır; sınıra (|dist| < tol) yakın olmayan her fark gerçek hatadır.
bool compare(const Frustum& f, const Boxes& b, std::uint32_t count, const std::uint8_t* a,
             const std::uint8_t* s, std::uint32_t* visible, std::uint32_t* boundary) {
    bool ok = true;
    *visible = 0;
    *boundary = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const int va = (a[i >> 3] >> (i & 7)) & 1, vs = (s[i >> 3] >> (i & 7)) & 1;
        *visible += vs;
        if (va != vs) {
            if (min_dist(f, b, i) < 1e-2) { ++*boundary; continue; }
            std::printf("  HATA: kutu %u simd=%d skaler=%d\n", i, va, vs);
            ok = false;
        }
    }
    return ok;
}

template <class Fn>
double bench_ns(Fn fn) {
    double best = 1e300;
    for (int r = 0; r < 200; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        const auto t1 = std::chrono::steady_clock::now();
        const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        if (ns < best) best = ns;
    }
    return best;
}

} // namespace

int main() {
    std::printf("CPU yolu: %s | section: %u\n", cull_path_name(), kCount);
    const CullFn simd = cull_best();
    if (cull_path() == kCullScalar) {
        std::printf("SIMD yok: sadece skaler yol var, karsilastirma atlandi.\n");
        return 0;
    }

    Boxes b = alloc_boxes();
    auto* ma = static_cast<std::uint8_t*>(_aligned_malloc(kStride / 8, 64));
    auto* ms = static_cast<std::uint8_t*>(_aligned_malloc(kStride / 8, 64));
    bool ok = true;

    // 1) Gerçekçi ızgara + 64 kamera yönü.
    fill_grid(b);
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> U(-1.0f, 1.0f);
    std::uint32_t vis = 0, bnd = 0, bndTotal = 0;
    for (int k = 0; k < 64; ++k) {
        const Frustum f = camera_frustum(U(rng) * 8, 70 + U(rng) * 30, U(rng) * 8, U(rng) * 3.14159f, U(rng) * 1.4f);
        simd(f, b.axis, kCount, ma);
        cull_scalar(f, b.axis, kCount, ms);
        ok &= compare(f, b, kCount, ma, ms, &vis, &bnd);
        bndTotal += bnd;
    }
    std::printf("[1] izgara 64 kamera: %s (son karede gorunur %u/%u, sinir farki %u)\n",
                ok ? "OK" : "BASARISIZ", vis, kCount, bndTotal);

    // 2) Rastgele kutular, rastgele düzlemler, 8'in katı olmayan sayılar (kuyruk yolu).
    bool ok2 = true;
    for (int k = 0; k < 32; ++k) {
        const std::uint32_t n = kCount - static_cast<std::uint32_t>(k * 7 % 8) - 3;
        for (std::uint32_t i = 0; i < n; ++i) {
            const float x = U(rng) * 600, y = U(rng) * 200, z = U(rng) * 600, s = (U(rng) + 1.0f) * 20;
            b.axis[kMinX][i] = x; b.axis[kMaxX][i] = x + s;
            b.axis[kMinY][i] = y; b.axis[kMaxY][i] = y + s;
            b.axis[kMinZ][i] = z; b.axis[kMaxZ][i] = z + s;
        }
        Frustum f{};
        for (int p = 0; p < 6; ++p) set_plane(f, p, U(rng), U(rng), U(rng), U(rng) * 300);
        std::memset(ma, 0xAA, kStride / 8);
        std::memset(ms, 0x55, kStride / 8);
        simd(f, b.axis, n, ma);
        cull_scalar(f, b.axis, n, ms);
        // Son bayttaki kullanılmayan bitler iki yolda da 0 olmalı (Java tarafı bayt bayt okuyabilir).
        const std::uint32_t last = (n - 1) >> 3, tail = n & 7;
        if (tail) {
            const auto unused = static_cast<std::uint8_t>(~((1u << tail) - 1u));
            if ((ma[last] & unused) || (ms[last] & unused)) { std::printf("  HATA: kuyruk bitleri kirli\n"); ok2 = false; }
        }
        ok2 &= compare(f, b, n, ma, ms, &vis, &bnd);
    }
    std::printf("[2] rastgele kutu/duzlem + kuyruk: %s\n", ok2 ? "OK" : "BASARISIZ");

    // 3) Benchmark: gerçekçi ızgara, tek kamera.
    fill_grid(b);
    const Frustum f = camera_frustum(0, 80, 0, 0.7f, -0.2f);
    const double tAvx = bench_ns([&] { simd(f, b.axis, kCount, ma); });
    const double tSca = bench_ns([&] { cull_scalar(f, b.axis, kCount, ms); });
    std::printf("[3] %u section: %s %.1f us (%.2f ns/section) | skaler %.1f us (%.2f ns/section) | hizlanma x%.1f\n",
                kCount, cull_path_name(), tAvx / 1000, tAvx / kCount, tSca / 1000, tSca / kCount, tSca / tAvx);

    // 4) v6.3 çok çekirdekli yol: tek iş parçacığı sonucuyla bayt bayt aynı olmalı (kuyruk dahil).
    bool ok4 = true;
    for (int k = 0; k < 24; ++k) {
        const std::uint32_t n = k == 0 ? kCullMtMin - 1 : kCount - static_cast<std::uint32_t>(k * 977 % 5000);
        const Frustum fk = camera_frustum(U(rng) * 8, 70 + U(rng) * 30, U(rng) * 8, U(rng) * 3.14159f, U(rng) * 1.4f);
        std::memset(ma, 0xAA, kStride / 8);
        std::memset(ms, 0x55, kStride / 8);
        cull_mt(simd, fk, b.axis, n, ma, 3);
        simd(fk, b.axis, n, ms);
        if (std::memcmp(ma, ms, (n + 7) / 8) != 0) { std::printf("  HATA: mt farki n=%u\n", n); ok4 = false; }
    }
    const double tMt = bench_ns([&] { cull_mt(simd, f, b.axis, kCount, ma); });
    std::printf("[4] cok cekirdek (%u isci): %s | %.1f us | tek cekirdege gore x%.1f\n", cull_mt_workers(),
                ok4 ? "OK" : "BASARISIZ", tMt / 1000, tAvx / tMt);

    // 5) v6.4 güvenlik: art arda gelen çağrılar her seferinde YENİ tamponla (oyun tamponu büyütüp eskisini bırakabilir).
    // Geç uyanan bir işçi eski işin işaretçisiyle yeni işin bloklarını yazamamalı. Önceki tampon her çağrıdan sonra
    // 0xEE ile doldurulup serbest bırakılır; maske dışına (koruma baytları) yazılırsa ya da sonuç farklıysa hata.
    // ThreadSanitizer derlemesinde (docs/security.md, "Testler") veri yarışı da yakalanır.
    bool ok5 = true;
    std::mt19937 r5(77);
    for (int k = 0; k < 400 && ok5; ++k) {
        const std::uint32_t n = kCullMtMin + static_cast<std::uint32_t>(r5() % (kCount - kCullMtMin));
        const std::uint32_t mb = (n + 7) / 8;
        auto* m1 = static_cast<std::uint8_t*>(std::malloc(mb + 64));
        auto* m2 = static_cast<std::uint8_t*>(std::malloc(mb));
        std::memset(m1, 0xC3, mb + 64);
        const Frustum fk = camera_frustum(U(rng) * 8, 70 + U(rng) * 30, U(rng) * 8, U(rng) * 3.14159f, U(rng) * 1.4f);
        cull_mt(simd, fk, b.axis, n, m1, 1 + static_cast<unsigned>(k % 4));
        simd(fk, b.axis, n, m2);
        if (std::memcmp(m1, m2, mb) != 0) { std::printf("  HATA: ardisik cagri farki n=%u\n", n); ok5 = false; }
        for (int g = 0; g < 64; ++g)
            if (m1[mb + g] != 0xC3) { std::printf("  HATA: maske disina yazildi n=%u\n", n); ok5 = false; break; }
        std::memset(m1, 0xEE, mb + 64);
        std::free(m1);
        std::free(m2);
    }
    std::printf("[5] ardisik cagri + koruma baytlari (400 tur): %s\n", ok5 ? "OK" : "BASARISIZ");
    // Küçük işler (2 blok) art arda: çağıran iş parçacığı çoğu zaman işi işçiler uyanmadan bitirir, böylece "geç uyanan
    // işçi" yolu binlerce kez denenir. Her turda maske tamponu değişir (iki tampon dönüşümlü, biri hep çöp doldurulur).
    bool ok6 = true;
    {
        const std::uint32_t n = kCullMtMin;
        std::uint8_t* bufs[2] = {static_cast<std::uint8_t*>(std::malloc(n / 8 + 64)), static_cast<std::uint8_t*>(std::malloc(n / 8 + 64))};
        auto* ref = static_cast<std::uint8_t*>(std::malloc(n / 8));
        simd(f, b.axis, n, ref);
        for (int k = 0; k < 20000 && ok6; ++k) {
            std::uint8_t* cur = bufs[k & 1];
            std::uint8_t* old = bufs[(k + 1) & 1];
            std::memset(cur, 0xC3, n / 8 + 64);
            std::memset(old, 0xC3, n / 8 + 64);
            cull_mt(simd, f, b.axis, n, cur, 4);
            if (std::memcmp(cur, ref, n / 8) != 0) ok6 = false;
            for (std::uint32_t g = 0; g < n / 8 + 64 && ok6; ++g)
                if (old[g] != 0xC3) ok6 = false;  // önceki turun tamponuna sonradan yazıldı
        }
        std::free(bufs[0]), std::free(bufs[1]), std::free(ref);
    }
    std::printf("[6] gec uyanan isci + tampon degisimi (20000 tur): %s\n", ok6 ? "OK" : "BASARISIZ");
    cull_mt_shutdown();

    for (int a = 0; a < kAxisCount; ++a) _aligned_free(b.axis[a]);  // v7.1 ASAN: sızıntı yok
    _aligned_free(ma), _aligned_free(ms);
    const bool all = ok && ok2 && ok4 && ok5 && ok6;
    std::printf("%s\n", all ? "SONUC: BASARILI" : "SONUC: BASARISIZ");
    return all ? 0 : 1;
}

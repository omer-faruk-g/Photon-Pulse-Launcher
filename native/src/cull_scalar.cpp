// cull_scalar.cpp — taban (SSE2 / ARM64 taban) referans uygulama + CPU'ya göre dağıtım.
// Bu dosya AVX bayrağı OLMADAN derlenir: AVX2'siz işlemcide de güvenle çalışır.
#include "cull.h"

namespace hybrid {

void cull_scalar_range(const Frustum& f, const float* const soa[kAxisCount],
                       std::uint32_t begin, std::uint32_t count, std::uint8_t* outMask) {
    for (std::uint32_t base = begin; base < count; base += 8) {
        const std::uint32_t end = (count - base < 8) ? count : base + 8;
        std::uint8_t bits = 0;
        for (std::uint32_t i = base; i < end; ++i) {
            bool inside = true;
            for (int p = 0; p < 6; ++p) {
                // p-vertex: düzlem normali yönünde en uzak köşe; o bile dışarıdaysa kutu tamamen dışarıda.
                const float x = f.nx[p] >= 0.0f ? soa[kMaxX][i] : soa[kMinX][i];
                const float y = f.ny[p] >= 0.0f ? soa[kMaxY][i] : soa[kMinY][i];
                const float z = f.nz[p] >= 0.0f ? soa[kMaxZ][i] : soa[kMinZ][i];
                // !(dist < 0): NaN'da AVX2 yolu (_CMP_LT_OQ) ile aynı sonuç → görünür say.
                inside &= !((f.nx[p] * x + f.ny[p] * y + f.nz[p] * z + f.d[p]) < 0.0f);
            }
            bits |= static_cast<std::uint8_t>(inside) << (i - base);
        }
        outMask[base >> 3] = bits;
    }
}

void cull_scalar(const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
                 std::uint8_t* outMask) {
    cull_scalar_range(f, soa, 0, count, outMask);
}

namespace {
#if defined(__x86_64__) || defined(__i386__)
// compiler-rt, AVX için işletim sisteminin YMM durumunu kaydettiğini (OSXSAVE/XGETBV) de kontrol eder.
bool detect_avx2() {
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
}
const int    g_path = detect_avx2() ? kCullAvx2 : kCullScalar;
const CullFn g_best = g_path == kCullAvx2 ? &cull_avx2 : &cull_scalar;
#elif defined(__aarch64__)
const int    g_path = kCullNeon;  // ARMv8-A: NEON her çekirdekte var
const CullFn g_best = &cull_neon;
#else
const int    g_path = kCullScalar;
const CullFn g_best = &cull_scalar;
#endif
} // namespace

CullFn      cull_best() { return g_best; }
bool        cull_uses_avx2() { return g_path == kCullAvx2; }
int         cull_path() { return g_path; }
const char* cull_path_name() { return g_path == kCullAvx2 ? "AVX2+FMA" : g_path == kCullNeon ? "NEON" : "skaler"; }

} // namespace hybrid

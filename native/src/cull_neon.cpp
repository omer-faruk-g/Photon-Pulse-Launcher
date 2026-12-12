// cull_neon.cpp — ARM64 (Android: Zalith/PojavLauncher, Linux ARM) NEON frustum culling: 8 AABB / iterasyon,
// iki 4'lü yarım. ARMv8-A'da NEON (Advanced SIMD) zorunludur: çalışma anı kontrolü gerekmez. FMA (vfmaq_f32)
// AVX2 yoluyla aynı sırada kullanılır; NaN mesafe "görünür" sayılır (skaler ve AVX2 ile aynı).
#if defined(__aarch64__)
#include <arm_neon.h>

#include "cull.h"

namespace hybrid {

void cull_neon(const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
               std::uint8_t* outMask) {
    const float* px[6];
    const float* py[6];
    const float* pz[6];
    float32x4_t nx[6], ny[6], nz[6], d[6];
    for (int p = 0; p < 6; ++p) {
        px[p] = f.nx[p] >= 0.0f ? soa[kMaxX] : soa[kMinX];
        py[p] = f.ny[p] >= 0.0f ? soa[kMaxY] : soa[kMinY];
        pz[p] = f.nz[p] >= 0.0f ? soa[kMaxZ] : soa[kMinZ];
        nx[p] = vdupq_n_f32(f.nx[p]);
        ny[p] = vdupq_n_f32(f.ny[p]);
        nz[p] = vdupq_n_f32(f.nz[p]);
        d[p]  = vdupq_n_f32(f.d[p]);
    }
    const float32x4_t zero = vdupq_n_f32(0.0f);
    static const std::uint32_t kBitsLo[4] = {1, 2, 4, 8};
    const uint32x4_t bits = vld1q_u32(kBitsLo);
    const std::uint32_t full = count & ~7u;
    for (std::uint32_t i = 0; i < full; i += 8) {
        uint32x4_t outLo = vdupq_n_u32(0), outHi = vdupq_n_u32(0);
        for (int p = 0; p < 6; ++p) {
            float32x4_t lo = vfmaq_f32(d[p], nx[p], vld1q_f32(px[p] + i));
            float32x4_t hi = vfmaq_f32(d[p], nx[p], vld1q_f32(px[p] + i + 4));
            lo = vfmaq_f32(lo, ny[p], vld1q_f32(py[p] + i));
            hi = vfmaq_f32(hi, ny[p], vld1q_f32(py[p] + i + 4));
            lo = vfmaq_f32(lo, nz[p], vld1q_f32(pz[p] + i));
            hi = vfmaq_f32(hi, nz[p], vld1q_f32(pz[p] + i + 4));
            outLo = vorrq_u32(outLo, vcltq_f32(lo, zero));
            outHi = vorrq_u32(outHi, vcltq_f32(hi, zero));
        }
        // Şerit maskesi -> 4 bit (vaddvq: yatay toplam), iki yarım = 1 bayt; dışarıda olmayan = görünür.
        const std::uint32_t out = vaddvq_u32(vandq_u32(outLo, bits)) | (vaddvq_u32(vandq_u32(outHi, bits)) << 4);
        outMask[i >> 3] = static_cast<std::uint8_t>(~out);
    }
    if (full < count) cull_scalar_range(f, soa, full, count, outMask);
}

} // namespace hybrid
#endif

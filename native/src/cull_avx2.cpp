// cull_avx2.cpp — 8 AABB / iterasyon frustum culling. Sadece bu dosya -mavx2 -mfma ile derlenir;
// yalnızca cull_best() AVX2 desteği doğruladıktan sonra çağrılır.
#include <immintrin.h>

#include "cull.h"

namespace hybrid {

void cull_avx2(const Frustum& f, const float* const soa[kAxisCount], std::uint32_t count,
               std::uint8_t* outMask) {
    // Düzlem başına sabitler döngü dışında: p-vertex dizisi normalin işaretiyle bir kez seçilir,
    // böylece iç döngüde ne dal ne blend kalır.
    const float* px[6];
    const float* py[6];
    const float* pz[6];
    __m256 nx[6], ny[6], nz[6], d[6];
    for (int p = 0; p < 6; ++p) {
        px[p] = f.nx[p] >= 0.0f ? soa[kMaxX] : soa[kMinX];
        py[p] = f.ny[p] >= 0.0f ? soa[kMaxY] : soa[kMinY];
        pz[p] = f.nz[p] >= 0.0f ? soa[kMaxZ] : soa[kMinZ];
        nx[p] = _mm256_set1_ps(f.nx[p]);
        ny[p] = _mm256_set1_ps(f.ny[p]);
        nz[p] = _mm256_set1_ps(f.nz[p]);
        d[p]  = _mm256_set1_ps(f.d[p]);
    }

    const __m256 zero = _mm256_setzero_ps();
    const std::uint32_t full = count & ~7u;
    for (std::uint32_t i = 0; i < full; i += 8) {
        __m256 outside = zero;
        for (int p = 0; p < 6; ++p) {
            // dist = nx*x + ny*y + nz*z + d  (3 FMA)
            __m256 dist = _mm256_fmadd_ps(nx[p], _mm256_load_ps(px[p] + i), d[p]);
            dist = _mm256_fmadd_ps(ny[p], _mm256_load_ps(py[p] + i), dist);
            dist = _mm256_fmadd_ps(nz[p], _mm256_load_ps(pz[p] + i), dist);
            outside = _mm256_or_ps(outside, _mm256_cmp_ps(dist, zero, _CMP_LT_OQ));
        }
        // movemask: işaret biti 1 = dışarıda → tersle, 8 görünürlük biti = 1 bayt.
        outMask[i >> 3] = static_cast<std::uint8_t>(~_mm256_movemask_ps(outside));
    }
    if (full < count) cull_scalar_range(f, soa, full, count, outMask);
}

} // namespace hybrid
